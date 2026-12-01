#!/usr/bin/env bash
# Builds libvtr.so for Quest. Needs the Android NDK (ndkpath.txt or
# ANDROID_NDK_HOME) and dependencies restored into extern/ (`qpm restore`).
set -euo pipefail
cd "$(dirname "$0")/.."
BUILD_TYPE="${BUILD_TYPE:-RelWithDebInfo}"
cmake -G Ninja -DCMAKE_BUILD_TYPE="$BUILD_TYPE" -B build
cmake --build build
