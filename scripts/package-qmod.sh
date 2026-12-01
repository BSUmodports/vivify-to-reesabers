#!/usr/bin/env bash
# Packages build/libvtr.so and mod.json into VTR-v<version>.qmod (a zip).
# The version comes from qpm.json (authoritative; see scripts/version.py).
set -euo pipefail
cd "$(dirname "$0")/.."
python3 scripts/version.py check
version="$(python3 scripts/version.py get)"
so=build/libvtr.so
[ -f "$so" ] || { echo "error: $so not found; build first" >&2; exit 1; }
out="$(realpath -m "${1:-VTR-v${version}.qmod}")"
stage="$(mktemp -d)"
trap 'rm -rf "$stage"' EXIT
cp mod.json "$stage/"
cp "$so" "$stage/"
ndk="${ANDROID_NDK_HOME:-}"
[ -z "$ndk" ] && [ -f ndkpath.txt ] && ndk="$(cat ndkpath.txt)"
if [ "${STRIP:-1}" = "1" ] && [ -n "$ndk" ]; then
  "$ndk/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip" --strip-debug "$stage/libvtr.so"
fi
rm -f "$out"
(cd "$stage" && zip -q -X "$out" mod.json libvtr.so)
echo "$out"
