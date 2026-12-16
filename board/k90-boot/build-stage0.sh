#!/bin/bash
# Build minimal miro stage0 as an arm64 Mach-O iOS binary.
# Requires: xcrun + iPhoneOS SDK (restore path exported by K90's xnu26/env-macos.sh).
set -euo pipefail
SDK=$(xcrun --sdk iphoneos --show-sdk-path)
mkdir -p out
xcrun --sdk iphoneos clang -arch arm64 -isysroot "$SDK" -miphoneos-version-min=26.0 \
  -O2 -static -o out/stage0 stage0-min.c
file out/stage0
echo 'stage0 built: out/stage0'
