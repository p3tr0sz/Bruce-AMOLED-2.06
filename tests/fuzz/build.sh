#!/bin/sh
# Builds the libFuzzer targets into tests/fuzz/build/. Needs a clang with libFuzzer:
#   Linux: the distro clang.  macOS: Apple clang has none; use Homebrew LLVM, e.g.
#   CXX=/usr/local/opt/llvm@14/bin/clang++ tests/fuzz/build.sh
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
CXX=${CXX:-clang++}
mkdir -p "$HERE/build"
for t in ducky_expr ducky_program; do
  "$CXX" -std=gnu++17 -g -O1 -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=all \
    -I "$REPO/tests/unit/shim" -I "$REPO/src" \
    "$HERE/fuzz_$t.cpp" -o "$HERE/build/fuzz_$t"
  echo "built tests/fuzz/build/fuzz_$t"
done
