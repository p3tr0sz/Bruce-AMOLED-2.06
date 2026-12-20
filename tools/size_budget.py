#!/usr/bin/env python3
"""Firmware size budget check.

Compares each built environment's size against tools/size_budget.json and fails when a budget is
exceeded, so flash and RAM growth is a decision instead of a slow drift:

  app_image  firmware.bin, what goes into the app partition (also checked against the partition)
  dram       static DRAM: .dram0.data + .dram0.bss + .noinit (less heap at boot)
  iram       code in internal RAM: .iram0.*

Usage (after `pio run -e <env>`):
  python3 tools/size_budget.py                     # check every env in the budget file that is built
  python3 tools/size_budget.py -e waveshare-amoled-2-06
  python3 tools/size_budget.py --update -e <env>   # set the budget to current size + headroom

Raise a budget on purpose with --update (or by editing the JSON) in the same commit as the
change that needs it. Standard library only: the ELF is parsed here, no toolchain needed.
"""
import argparse, json, os, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
BUDGET_FILE = os.path.join(HERE, "size_budget.json")
METRICS = ("app_image", "dram", "iram")


def elf_sections(path):
    """Returns {section name: size} for a 32-bit little-endian ELF."""
    with open(path, "rb") as f:
        data = f.read()
    if data[:4] != b"\x7fELF" or data[4] != 1 or data[5] != 1:
        raise ValueError(f"{path}: not a 32-bit little-endian ELF")
    e_shoff, = struct.unpack_from("<I", data, 0x20)
    e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHH", data, 0x2E)

    def header(i):
        # name, type, flags, addr, offset, size
        return struct.unpack_from("<IIIIII", data, e_shoff + i * e_shentsize)

    strtab_off = header(e_shstrndx)[4]
    out = {}
    for i in range(e_shnum):
        name_off, _, _, _, _, size = header(i)
        end = data.index(b"\0", strtab_off + name_off)
        out[data[strtab_off + name_off : end].decode()] = size
    return out


def app_partition_size(csv_name):
    """Size of the first app partition in a partition CSV."""
    with open(os.path.join(REPO, csv_name)) as f:
        for line in f:
            line = line.split("#", 1)[0].strip()
            if not line:
                continue
            cols = [c.strip() for c in line.split(",")]
            if len(cols) >= 5 and cols[1] == "app":
                return int(cols[4], 0)
    raise ValueError(f"{csv_name}: no app partition")


def measure(build_dir):
    bin_path = os.path.join(build_dir, "firmware.bin")
    elf_path = os.path.join(build_dir, "firmware.elf")
    if not (os.path.exists(bin_path) and os.path.exists(elf_path)):
        return None
    s = elf_sections(elf_path)
    return {
        "app_image": os.path.getsize(bin_path),
        "dram": sum(v for k, v in s.items() if k.startswith(".dram0.") and k != ".dram0.dummy" and "heap" not in k)
        + s.get(".noinit", 0),
        "iram": sum(v for k, v in s.items() if k.startswith(".iram0.")),
    }


def round_up(n, step):
    return (n + step - 1) // step * step


def kib(n):
    return f"{n / 1024:,.1f} KiB"


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("-e", "--env", action="append", help="environment(s) to check (default: all built)")
    ap.add_argument("--update", action="store_true", help="set budgets to current size + headroom")
    ap.add_argument("--build-dir", default=os.path.join(REPO, ".pio", "build"))
    args = ap.parse_args()

    with open(BUDGET_FILE) as f:
        cfg = json.load(f)
    envs = args.env or sorted(cfg["envs"])
    headroom = cfg["headroom"]

    failures, checked = [], 0
    for env in envs:
        spec = cfg["envs"].get(env)
        if spec is None:
            if not args.update:
                failures.append(f"{env}: not in {os.path.relpath(BUDGET_FILE, REPO)}; add it with --update")
                continue
            spec = cfg["envs"][env] = {"partitions": "custom_16Mb.csv"}
            print(f"{env}: new entry, partitions assumed {spec['partitions']}; edit the JSON if not")
        cur = measure(os.path.join(args.build_dir, env))
        if cur is None:
            msg = f"{env}: not built (run: pio run -e {env})"
            if args.env:
                failures.append(msg)
            else:
                print(f"skip {msg}")
            continue
        checked += 1
        part = app_partition_size(spec["partitions"])

        print(f"\n{env}")
        print(f"  {'metric':<10} {'current':>13} {'budget':>13} {'left':>12}")
        for m in METRICS:
            if args.update:
                spec[m] = round_up(cur[m] + headroom[m], 4096)
                if m == "app_image":
                    spec[m] = min(spec[m], part)  # never budget past the partition
            budget = spec[m]
            left = budget - cur[m]
            flag = "" if left >= 0 else "  OVER BUDGET"
            print(f"  {m:<10} {kib(cur[m]):>13} {kib(budget):>13} {kib(left):>12}{flag}")
            if left < 0:
                failures.append(f"{env}: {m} is {kib(cur[m])}, budget {kib(budget)} (+{kib(-left)})")
        used = cur["app_image"] / part * 100
        print(f"  app partition: {kib(cur['app_image'])} of {kib(part)} ({used:.1f}%)")
        if cur["app_image"] > part:
            failures.append(f"{env}: firmware.bin does not fit the app partition ({kib(part)})")

    if args.update:
        with open(BUDGET_FILE, "w") as f:
            json.dump(cfg, f, indent=2)
            f.write("\n")
        print(f"\nbudgets written to {os.path.relpath(BUDGET_FILE, REPO)}")
        return 0
    if not checked and not failures:
        failures.append("no environment in the budget file is built")
    if failures:
        print("\nsize budget check FAILED:")
        for f_ in failures:
            print(f"  - {f_}")
        print("If the growth is intended, rerun with --update and commit the new budget with it.")
        return 1
    print("\nsize budget check passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
