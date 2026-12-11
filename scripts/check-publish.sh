#!/usr/bin/env bash
# Checks that the published firmware is consistent before a commit goes live.
#
# GitHub Pages serves docs/ straight from main, so a missing or stale image
# reaches users with the next push. Run this before every release commit:
#
#   bash scripts/check-publish.sh
#
# It needs only bash and the standard tools that ship with macOS, Linux and
# Git for Windows (Git Bash). It changes nothing. Exit code 0 means every
# check passed; 1 means at least one failed.

set -u

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT" || exit 1

fails=0
fail() { echo "FAIL  $1"; fails=$((fails + 1)); }
pass() { echo "ok    $1"; }

# One byte of a file as two hex digits. $1 = file, $2 = offset in bytes.
byte_at() { od -An -tx1 -j "$2" -N 1 "$1" | tr -d ' \n'; }

# First string value of a JSON key. The manifests are flat enough for this.
json_value() { sed -n 's/.*"'"$2"'"[[:space:]]*:[[:space:]]*"\([^"]*\)".*/\1/p' "$1" | head -n 1; }

echo "== 1. docs/ is a copy of web-flasher/"
if diff -rq web-flasher docs >/dev/null 2>&1; then
  pass "docs/ and web-flasher/ are identical"
else
  fail "docs/ and web-flasher/ differ:"
  diff -rq web-flasher docs 2>&1 | sed 's/^/        /'
fi

echo "== 2. firmware/bin holds the same images as the flasher"
for f in firmware/bin/*.bin docs/firmware/*.bin; do
  name="$(basename "$f")"
  case " ${seen:-} " in *" $name "*) continue ;; esac
  seen="${seen:-} $name"
  a="firmware/bin/$name"
  b="docs/firmware/$name"
  if [ ! -f "$a" ]; then
    fail "$name is in docs/firmware but not in firmware/bin"
  elif [ ! -f "$b" ]; then
    fail "$name is in firmware/bin but not in docs/firmware"
  elif cmp -s "$a" "$b"; then
    pass "$name"
  else
    fail "$name differs between firmware/bin and docs/firmware"
  fi
done

echo "== 3. each manifest names a bootable image at the current version"
fw_version="$(sed -n 's/^#define FW_VERSION[[:space:]]*"\([^"]*\)".*/\1/p' firmware/src/config.h)"
if [ -z "$fw_version" ]; then
  fail "FW_VERSION not found in firmware/src/config.h"
else
  echo "      FW_VERSION is $fw_version"
fi

for m in docs/manifest*.json; do
  path="$(json_value "$m" path)"
  version="$(json_value "$m" version)"
  image="docs/$path"
  before=$fails

  if [ -z "$path" ]; then
    fail "$m: no \"path\" value"
    continue
  fi
  if [ ! -f "$image" ]; then
    fail "$m: image $image does not exist (the flasher would return a 404)"
    continue
  fi
  if ! grep -Eq '"offset"[[:space:]]*:[[:space:]]*0[[:space:]]*([,}]|$)' "$m"; then
    fail "$m: offset is not 0 (a merged image must be written at offset 0)"
  fi
  # A merged image has the bootloader at 0x1000 and the app at 0x10000, and
  # each starts with the ESP image magic byte. An app-only file copied here
  # by mistake fails this, and a board flashed with it does not boot.
  if [ "$(byte_at "$image" 4096)" != "e9" ] || [ "$(byte_at "$image" 65536)" != "e9" ]; then
    fail "$m: $image is not a merged image (no bootloader at 0x1000 or no app at 0x10000)"
  fi
  if [ -n "$fw_version" ]; then
    case "$version" in
      "$fw_version"*) ;;
      *) fail "$m: manifest version \"$version\" does not start with FW_VERSION $fw_version" ;;
    esac
    if ! grep -a -q -F "$fw_version" "$image"; then
      fail "$m: $image does not contain the version string $fw_version (image not rebuilt?)"
    fi
  fi
  [ "$fails" -eq "$before" ] && pass "$m -> $path ($version)"
done

echo "== 4. the flasher page names only manifests that exist"
for name in $(grep -o "manifest[A-Za-z0-9-]*\.json" docs/index.html | sort -u); do
  if [ -f "docs/$name" ]; then
    pass "$name"
  else
    fail "docs/index.html names $name, which does not exist"
  fi
done

echo
if [ "$fails" -eq 0 ]; then
  echo "All publish checks passed."
  exit 0
fi
echo "$fails publish check(s) failed."
exit 1
