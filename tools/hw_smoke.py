#!/usr/bin/env python3
"""Hardware smoke test over serial for the ESP32-S3 watches (USB-Serial/JTAG boards).

Resets the board (optionally flashing it first), records the boot log, and checks that it booted
once, cleanly, with enough heap, and that the serial CLI answers:

  - the ROM banner shows a normal flash boot (not the download mode esptool can leave it in)
  - exactly one boot in the capture window (no boot loop)
  - no panic, backtrace, abort, brownout, watchdog or 'Invalid IO' lines
  - the [PSRAM] boot line: PSRAM found and initialised, internal heap and largest block above limits
  - the `free` CLI command answers, with free heap above a limit

Run it with PlatformIO's Python, which has pyserial:
  ~/.platformio/penv/bin/python tools/hw_smoke.py                       # reset + check
  ~/.platformio/penv/bin/python tools/hw_smoke.py --flash waveshare-amoled-2-06
  ~/.platformio/penv/bin/python tools/hw_smoke.py --port /dev/cu.usbmodem1101 --log boot.log

Default heap limits are about 70% of what the AMOLED 2.06 shows (Dec 2026): 168 KB internal
free and a 90 KB largest block at boot, 132 KB free after boot. Exit code 0 when every check passes. Lines logged with [E] are listed as warnings; --strict makes
them failures.

Reset and flashing do not rely on esptool's auto-reset, which fails on these boards from macOS:
download mode is entered with a hand-timed DTR/RTS sequence, and the chip is brought out of it
with an RTS pulse, then the ROM banner is checked.
"""
import argparse, glob, os, re, subprocess, sys, time

try:
    import serial
except ImportError:
    sys.exit("pyserial missing: run with ~/.platformio/penv/bin/python")

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
BAUD = 115200

# Any of these in the log is a failure.
FATAL_PATTERNS = [
    ("panic", re.compile(r"Guru Meditation|panic'ed|abort\(\) was called|assert failed|Stack canary")),
    ("backtrace", re.compile(r"^Backtrace:", re.M)),
    ("brownout", re.compile(r"Brownout detector", re.I)),
    ("watchdog", re.compile(r"Task watchdog got triggered|rst:0x[0-9a-f]+ \((TG\dWDT|RTCWDT|INT_WDT|TASK_WDT)")),
    ("invalid IO", re.compile(r"Invalid IO")),
]
BANNER = re.compile(r"rst:0x[0-9a-f]+ \(([A-Z0-9_]+)\),boot:0x[0-9a-f]+ \(([A-Z_]+)")
PSRAM_LINE = re.compile(
    r"\[PSRAM\] init=(\d) found=(\d) total=(\d+) free=(\d+) \| internal free=(\d+) largest=(\d+)"
)
FREE_HEAP = re.compile(r"Free heap: (\d+)")
ERROR_LINE = re.compile(r"^\[\s*\d+\]\[E\].*$", re.M)


def find_port():
    ports = sorted(glob.glob("/dev/cu.usbmodem*") + glob.glob("/dev/ttyACM*"))
    if len(ports) != 1:
        sys.exit(f"found {len(ports)} candidate ports {ports}; pass --port")
    return ports[0]


def open_port(port):
    s = serial.Serial()
    s.port, s.baudrate, s.timeout = port, BAUD, 0.1
    s.dtr = s.rts = False  # set before open, so opening does not hold the chip in reset
    s.open()
    return s


def read_for(s, seconds):
    end, buf = time.monotonic() + seconds, bytearray()
    while time.monotonic() < end:
        buf += s.read(4096)
    return buf.decode("utf-8", "replace")


def reset_run(s):
    """Pulse RTS (EN) for a normal boot."""
    s.reset_input_buffer()
    s.rts = True
    time.sleep(0.1)
    s.rts = False


def enter_download(s):
    """DTR/RTS sequence with 0.1 s steps; returns the ROM banner text."""
    s.reset_input_buffer()
    for dtr, rts in ((True, False), (True, True), (False, True), (False, False)):
        s.dtr, s.rts = dtr, rts
        time.sleep(0.1)
    return read_for(s, 1.0)


def flash(port, env):
    image = os.path.join(REPO, ".pio", "build", env, "firmware.factory.bin")
    if not os.path.exists(image):
        sys.exit(f"{image} missing: run `pio run -e {env}` first")
    with open_port(port) as s:
        banner = enter_download(s)
    if "DOWNLOAD" not in banner:
        sys.exit(f"board did not enter download mode; ROM said:\n{banner.strip() or '(nothing)'}")
    print(f"flashing {os.path.relpath(image, REPO)} ...")
    cmd = [sys.executable, "-m", "esptool", "--chip", "esp32s3", "--port", port, "--baud", "921600",
           "--before", "no-reset", "--after", "no-reset", "write-flash", "0x0", image]
    if subprocess.run(cmd).returncode != 0:
        sys.exit("esptool failed")


def check(log, args):
    failures, warnings, info = [], [], []

    banners = BANNER.findall(log)
    if not banners:
        failures.append("no ROM boot banner: the port stayed silent (hung, or wrong port)")
    else:
        reason, mode = banners[0]
        info.append(f"boot: rst {reason}, {mode}")
        if mode.startswith("DOWNLOAD"):
            failures.append("chip is in download mode, not running the firmware")
        if len(banners) > 1:
            failures.append(f"rebooted {len(banners) - 1} time(s) during the capture: "
                            + ", ".join(r for r, _ in banners[1:]))

    for name, pat in FATAL_PATTERNS:
        m = pat.search(log)
        if m:
            line = log[log.rfind("\n", 0, m.start()) + 1 : log.find("\n", m.end())].strip()
            failures.append(f"{name}: {line[:160]}")

    m = PSRAM_LINE.search(log)
    if not m:
        failures.append("no [PSRAM] boot line: setup() did not get that far")
    else:
        init, found, total, _, internal, largest = map(int, m.groups())
        info.append(f"PSRAM {total // 1024} KiB, internal free {internal} B, largest block {largest} B")
        if args.psram and not (init and found):
            failures.append(f"PSRAM not available (init={init} found={found})")
        if internal < args.min_internal:
            failures.append(f"internal heap at boot {internal} B < {args.min_internal} B")
        if largest < args.min_largest:
            failures.append(f"largest internal block at boot {largest} B < {args.min_largest} B")

    frees = FREE_HEAP.findall(log)
    if not frees:
        failures.append("no reply to the `free` CLI command: UI loop or serial CLI not running")
    else:
        heap = int(frees[-1])
        info.append(f"`free` after boot: {heap} B")
        if heap < args.min_heap:
            failures.append(f"free heap after boot {heap} B < {args.min_heap} B")

    for line in ERROR_LINE.findall(log):
        (failures if args.strict else warnings).append(f"error log: {line.strip()[:160]}")
    return failures, warnings, info


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--port", help="serial port (default: the only /dev/cu.usbmodem* or /dev/ttyACM*)")
    ap.add_argument("--flash", metavar="ENV", help="flash .pio/build/ENV/firmware.factory.bin first")
    ap.add_argument("--boot-seconds", type=float, default=15, help="how long to record the boot (default 15)")
    ap.add_argument("--min-internal", type=int, default=120000, help="internal heap at boot, bytes")
    ap.add_argument("--min-largest", type=int, default=60000, help="largest internal block at boot, bytes")
    ap.add_argument("--min-heap", type=int, default=90000, help="`free` heap after boot, bytes")
    ap.add_argument("--no-psram", dest="psram", action="store_false", help="board has no PSRAM")
    ap.add_argument("--strict", action="store_true", help="[E] log lines fail the test")
    ap.add_argument("--log", default=os.path.join(REPO, ".pio", "hw_smoke.log"), help="where to save the log")
    args = ap.parse_args()

    port = args.port or find_port()
    if args.flash:
        flash(port, args.flash)

    print(f"resetting {port}, recording {args.boot_seconds:g} s of boot ...")
    with open_port(port) as s:
        time.sleep(0.3)  # opening can reset the chip itself; let that settle, then reset cleanly
        reset_run(s)
        log = read_for(s, args.boot_seconds)
        s.write(b"free\n")
        log += read_for(s, 2.0)

    os.makedirs(os.path.dirname(os.path.abspath(args.log)), exist_ok=True)
    with open(args.log, "w") as f:
        f.write(log)

    failures, warnings, info = check(log, args)
    for i in info:
        print(f"  {i}")
    for w in warnings:
        print(f"  warning: {w}")
    print(f"log: {os.path.relpath(args.log, REPO) if args.log.startswith(REPO) else args.log}")
    if failures:
        print("\nhardware smoke test FAILED:")
        for f_ in failures:
            print(f"  - {f_}")
        return 1
    print("\nhardware smoke test passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
