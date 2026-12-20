#!/usr/bin/env python3
"""Visual-regression smoke tests for the Bruce watch UI, on the SDL simulator.

Each file in scenarios/ is a simulator script that drives the UI to a screen and takes one or
more screenshots with `shot <name>.png`. This runner plays every scenario headless, then
compares each screenshot against a committed baseline in baselines/<scenario>__<name>.png,
pixel for pixel. A mismatch over the tolerance fails the run and the offending/expected/diff
images are written under out/ for inspection.

    python3 run.py                 # run all scenarios, compare to baselines
    python3 run.py home power_menu  # run only the named scenarios
    python3 run.py --update        # (re)write baselines from this run instead of comparing
    python3 run.py --list          # list scenarios

The clock is live (the simulator reads the host time), so a scenario masks the areas that hold
the time with directives at the top of its script:

    # ignore_top 220      -- ignore every pixel in the top N rows
    # ignore 10 60 200 40 -- ignore the rectangle x y w h (repeatable)

No third-party packages: PNG is decoded here with zlib from the standard library.
"""
import os, sys, zlib, struct, subprocess, shutil, tempfile, glob

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", ".."))
# BRUCE_SIM picks another simulator binary, e.g. the sanitizer build in simulator/build-asan
SIM = os.path.abspath(os.environ.get("BRUCE_SIM") or os.path.join(HERE, "..", "build", "bruce-sim"))
# Sanitizer reports in the simulator's stderr fail the scenario even if it exited cleanly
SANITIZER_MARKERS = ("ERROR: AddressSanitizer", "runtime error:", "ERROR: LeakSanitizer")
SD_SRC = os.path.join(REPO, "sd_files")
SCEN_DIR = os.path.join(HERE, "scenarios")
BASE_DIR = os.path.join(HERE, "baselines")
OUT_DIR = os.path.join(HERE, "out")

# A changed pixel counts if any channel differs by more than this (JPEG-free PNGs are exact, so
# this only absorbs the rare off-by-one; real regressions move far more than one level).
CHANNEL_TOL = 0
# The run fails if more than this fraction of the compared (non-ignored) pixels changed.
MAX_FRAC = 0.0
MAX_CHANGED = 0  # screenshots are lossless and deterministic: no changed pixel outside the masks


def decode_png(path):
    """Return (w, h, bytes rgb) for an 8-bit RGB or RGBA, non-interlaced PNG."""
    with open(path, "rb") as f:
        data = f.read()
    assert data[:8] == b"\x89PNG\r\n\x1a\n", f"{path}: not a PNG"
    pos = 8
    w = h = depth = ctype = None
    idat = b""
    while pos < len(data):
        (length,) = struct.unpack(">I", data[pos : pos + 4])
        ctype_tag = data[pos + 4 : pos + 8]
        body = data[pos + 8 : pos + 8 + length]
        pos += 12 + length
        if ctype_tag == b"IHDR":
            w, h, depth, ctype = struct.unpack(">IIBB", body[:10])
            assert depth == 8, f"{path}: only 8-bit supported"
            assert ctype in (2, 6), f"{path}: only RGB/RGBA supported"
        elif ctype_tag == b"IDAT":
            idat += body
        elif ctype_tag == b"IEND":
            break
    raw = zlib.decompress(idat)
    chans = 3 if ctype == 2 else 4
    stride = w * chans
    out = bytearray(w * h * 3)
    prev = bytearray(stride)
    p = 0
    for y in range(h):
        filt = raw[p]
        p += 1
        line = bytearray(raw[p : p + stride])
        p += stride
        if filt == 1:  # Sub
            for i in range(chans, stride):
                line[i] = (line[i] + line[i - chans]) & 0xFF
        elif filt == 2:  # Up
            for i in range(stride):
                line[i] = (line[i] + prev[i]) & 0xFF
        elif filt == 3:  # Average
            for i in range(stride):
                a = line[i - chans] if i >= chans else 0
                line[i] = (line[i] + ((a + prev[i]) >> 1)) & 0xFF
        elif filt == 4:  # Paeth
            for i in range(stride):
                a = line[i - chans] if i >= chans else 0
                b = prev[i]
                c = prev[i - chans] if i >= chans else 0
                pp = a + b - c
                pa, pb, pc = abs(pp - a), abs(pp - b), abs(pp - c)
                pr = a if pa <= pb and pa <= pc else (b if pb <= pc else c)
                line[i] = (line[i] + pr) & 0xFF
        # pack to RGB
        for x in range(w):
            si = x * chans
            di = (y * w + x) * 3
            out[di] = line[si]
            out[di + 1] = line[si + 1]
            out[di + 2] = line[si + 2]
        prev = line
    return w, h, bytes(out)


def write_png(path, w, h, rgb):
    raw = bytearray()
    for y in range(h):
        raw.append(0)
        raw += rgb[y * w * 3 : (y + 1) * w * 3]
    body = bytearray(b"\x89PNG\r\n\x1a\n")

    def chunk(tag, data):
        body.extend(struct.pack(">I", len(data)))
        body.extend(tag)
        body.extend(data)
        body.extend(struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF))

    chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    chunk(b"IDAT", zlib.compress(bytes(raw), 6))
    chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(body)


def parse_scenario(path):
    """Return (script_text, mask_rects). Directive lines (# ...) are stripped from the script."""
    masks = []
    cmds = []
    for line in open(path):
        s = line.strip()
        if s.startswith("# ignore_top"):
            masks.append((0, 0, 10 ** 9, int(s.split()[2])))
        elif s.startswith("# ignore "):
            x, y, w, h = (int(v) for v in s.split()[2:6])
            masks.append((x, y, w, h))
        elif s and not s.startswith("#"):
            cmds.append(s)
    return "; ".join(cmds), masks


def run_sim(script, outdir):
    data = os.path.join(outdir, "data")
    os.makedirs(os.path.join(data, "sd"), exist_ok=True)
    if os.path.isdir(SD_SRC):
        shutil.copytree(SD_SRC, os.path.join(data, "sd"), dirs_exist_ok=True)
    r = subprocess.run(
        [SIM, "--data", "data", "--headless", "--script", script],
        cwd=outdir,
        capture_output=True,
        text=True,
        timeout=int(os.environ.get("BRUCE_SIM_TIMEOUT", "120")),
    )
    return r


def masked(rgb, w, h, masks):
    """Zero out masked pixels so they never count toward a diff."""
    buf = bytearray(rgb)
    for (mx, my, mw, mh) in masks:
        for y in range(my, min(h, my + mh)):
            x0 = max(0, mx)
            x1 = min(w, mx + mw)
            row = (y * w + x0) * 3
            for i in range((x1 - x0) * 3):
                buf[row + i] = 0
    return bytes(buf)


def compare(got, base, masks):
    gw, gh, grgb = got
    bw, bh, brgb = base
    if (gw, gh) != (bw, bh):
        return None, f"size {gw}x{gh} != baseline {bw}x{bh}"
    grgb = masked(grgb, gw, gh, masks)
    brgb = masked(brgb, bw, bh, masks)
    changed = 0
    covered = bytearray(gw * gh)
    for (mx, my, mw, mh) in masks:
        for y in range(max(0, my), min(gh, my + mh)):
            for x in range(max(0, mx), min(gw, mx + mw)):
                covered[y * gw + x] = 1
    masked_px = sum(covered)
    for i in range(0, len(grgb), 3):
        if (
            abs(grgb[i] - brgb[i]) > CHANNEL_TOL
            or abs(grgb[i + 1] - brgb[i + 1]) > CHANNEL_TOL
            or abs(grgb[i + 2] - brgb[i + 2]) > CHANNEL_TOL
        ):
            changed += 1
    total = max(1, gw * gh - masked_px)
    frac = changed / total
    return (changed, total, frac, grgb, brgb), None


def diff_image(got, base, w, h):
    # callers pass the masked buffers so the diff matches compare()
    grgb, brgb = got, base
    out = bytearray(w * h * 3)
    for i in range(0, len(grgb), 3):
        if (
            abs(grgb[i] - brgb[i]) > CHANNEL_TOL
            or abs(grgb[i + 1] - brgb[i + 1]) > CHANNEL_TOL
            or abs(grgb[i + 2] - brgb[i + 2]) > CHANNEL_TOL
        ):
            out[i] = 255  # mark changed pixels red
        else:
            v = (grgb[i] + grgb[i + 1] + grgb[i + 2]) // 6  # dim the unchanged background
            out[i] = out[i + 1] = out[i + 2] = v
    return bytes(out)


def main():
    args = sys.argv[1:]
    update = "--update" in args
    args = [a for a in args if a != "--update"]
    scenarios = sorted(os.path.basename(p)[:-4] for p in glob.glob(os.path.join(SCEN_DIR, "*.txt")))
    if "--list" in args:
        print("\n".join(scenarios))
        return 0
    wanted = [a for a in args if not a.startswith("-")]
    if wanted:
        unknown = [w for w in wanted if w not in scenarios]
        if unknown:
            print(f"unknown scenario(s): {', '.join(unknown)}")
            return 2
        scenarios = [s for s in scenarios if s in wanted]
    if not scenarios:
        print("no scenarios selected")
        return 2
    if not os.path.exists(SIM):
        print(f"simulator not built: {SIM}\n  cmake -S simulator -B simulator/build && cmake --build simulator/build -j")
        return 2
    os.makedirs(BASE_DIR, exist_ok=True)
    shutil.rmtree(OUT_DIR, ignore_errors=True)
    os.makedirs(OUT_DIR, exist_ok=True)

    failures = []
    for name in scenarios:
        script, masks = parse_scenario(os.path.join(SCEN_DIR, name + ".txt"))
        outdir = os.path.join(OUT_DIR, name)
        os.makedirs(outdir, exist_ok=True)
        try:
            r = run_sim(script, outdir)
        except subprocess.TimeoutExpired:
            failures.append(f"{name}: simulator timed out")
            continue
        report = next((m for m in SANITIZER_MARKERS if m in r.stderr), None)
        if report or r.returncode != 0:
            log = os.path.join(OUT_DIR, name + ".stderr.txt")
            with open(log, "w") as f:
                f.write(r.stderr)
        if report:
            failures.append(f"{name}: sanitizer report ({report}), full log in {log}")
            continue
        if r.returncode != 0:
            failures.append(f"{name}: simulator exited with {r.returncode}\n{r.stderr[-400:]}")
            continue
        shots = sorted(glob.glob(os.path.join(outdir, "*.png")))
        expected = {os.path.basename(p)[len(name) + 2:] for p in glob.glob(os.path.join(BASE_DIR, name + "__*.png"))}
        for miss in sorted(expected - {os.path.basename(p) for p in shots}):
            failures.append(f"{name}: expected screenshot {miss} was not produced")
        if not shots:
            failures.append(f"{name}: produced no screenshot\n{r.stderr[-400:]}")
            continue
        for shot in shots:
            shot_name = os.path.basename(shot)[:-4]
            key = f"{name}__{shot_name}"
            base_path = os.path.join(BASE_DIR, key + ".png")
            if update:
                shutil.copy(shot, base_path)
                print(f"  baseline updated: {key}")
                continue
            if not os.path.exists(base_path):
                failures.append(f"{key}: no baseline (run with --update to create)")
                continue
            got = decode_png(shot)
            base = decode_png(base_path)
            res, err = compare(got, base, masks)
            if err:
                failures.append(f"{key}: {err}")
                continue
            changed, total, frac, mg, mb = res
            bad = changed > MAX_CHANGED
            status = "FAIL" if bad else "ok"
            print(f"  {status:4} {key}: {changed}/{total} px changed ({frac*100:.3f}%)")
            if bad:
                write_png(os.path.join(OUT_DIR, key + ".diff.png"), got[0], got[1], diff_image(mg, mb, got[0], got[1]))
                shutil.copy(base_path, os.path.join(OUT_DIR, key + ".expected.png"))
                shutil.copy(shot, os.path.join(OUT_DIR, key + ".actual.png"))
                failures.append(f"{key}: {changed} px changed (budget {MAX_CHANGED})")

    print()
    if update and not failures:
        print("baselines written.")
        return 0
    if failures:
        print(f"{len(failures)} failure(s):")
        for f in failures:
            print("  - " + f)
        print(f"\ndiffs in {OUT_DIR}/")
        return 1
    print(f"all {len(scenarios)} scenario(s) passed.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
