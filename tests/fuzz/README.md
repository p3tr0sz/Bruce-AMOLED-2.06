# Parser fuzzing

libFuzzer targets for the firmware's parsers, built for the host with AddressSanitizer and
UndefinedBehaviorSanitizer. Each target also checks invariants, not only crashes:

- `fuzz_ducky_expr`: DuckyScript expressions and `VAR` assignments (`ducky_expr.cpp`). Results
  must be deterministic, every failure must carry an error, and only a successful assignment may
  add a variable.
- `fuzz_ducky_program`: whole payloads through `DEFINE` expansion and the block parser
  (`ducky_program.cpp`). An accepted jump table must be consistent (targets in range, WHILE and
  END_WHILE paired, ELSE branches ending at an END_IF, functions at their FUNCTION lines), and
  every parse error must name its line.

## Run

```sh
tests/fuzz/build.sh                                   # Linux: distro clang
CXX=/usr/local/opt/llvm@14/bin/clang++ tests/fuzz/build.sh   # macOS: Apple clang has no libFuzzer

mkdir -p /tmp/work && cp tests/fuzz/corpus/ducky_program/* /tmp/work/
tests/fuzz/build/fuzz_ducky_program /tmp/work -dict=tests/fuzz/ducky.dict -max_total_time=600
```

Fuzz a copy of the corpus, as above, so the committed seeds stay small. A crash is saved as
`crash-<hash>` (or `timeout-` / `oom-`). Replay one with `tests/fuzz/build/fuzz_<target> <file>`.

## Corpus

`corpus/<target>/` holds the seeds: hand-written expressions, and for payloads the on-device test
payloads from `src/modules/badusb_ble/tests/`. When a finding is fixed, add its input as
`regress_<what>.txt` so every later run replays it. `regress_define_chain.txt` is the first: 26
chained DEFINEs that doubled a line each step (2^25 copies) and hung the runner, fixed by capping
expansion at `DUCKY_DEFINE_MAX_LINE`.

CI (`.github/workflows/tests.yml`) fuzzes each target for two minutes on every push.

## Adding a target

Code under test must build on the host (see `tests/unit/README.md`; the same `shim/Arduino.h`
is used). Write `fuzz_<name>.cpp` with `LLVMFuzzerTestOneInput`, add the name to `build.sh` and
the CI loop, and add seeds under `corpus/<name>/`.
