#!/usr/bin/env bash
# Builds and runs every host unit test in this folder. No PlatformIO, no ESP32 toolchain, no board.
#   bash firmware/test/host/run.sh             all tests
#   bash firmware/test/host/run.sh gps mesh    only gps_tests.cpp and mesh_tests.cpp
# CXX picks the compiler (default g++). SAN replaces the sanitizer flags: SAN= builds without them, for a
# compiler that has no sanitizer libraries (MinGW).
#
# Each test file is built twice, as the English and as the Thai (LANG_TH) firmware.
# -funsigned-char: plain char is unsigned on the ESP32, so bytes above 0x7F behave as they do on the board.
# The sanitizers are part of the tests: a read past a buffer only fails the run when they are on, and
# without -fno-sanitize-recover=all an undefined behavior report prints and the run still passes.
set -eu

here="$(cd "$(dirname "$0")" && pwd)"
src="$here/../../src"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT

[ $# -gt 0 ] || set -- "$here"/*_tests.cpp

san="${SAN--fsanitize=address,undefined -fno-sanitize-recover=all}"
failed=0
for file in "$@"; do
  case "$file" in *.cpp) ;; *) file="$here/${file}_tests.cpp" ;; esac
  name="$(basename "$file" .cpp)"
  for lang in en th; do
    flag=""
    [ "$lang" = th ] && flag="-DLANG_TH=1"
    echo "== $name ($lang)"
    "${CXX:-g++}" -std=c++17 -g -Wall -Wextra -funsigned-char \
        $san $flag -I "$src" "$file" -o "$out/$name-$lang" && "$out/$name-$lang" || failed=1
  done
done

[ "$failed" = 0 ] && echo "ALL PASSED" || echo "FAILED"
exit "$failed"
