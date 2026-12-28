#!/bin/sh
set -eu
cd "$(dirname "$0")"
app="out/Maschine+ emulator.app/Contents"
mkdir -p "$app/MacOS"
xcrun --sdk macosx clang++ -std=c++20 -stdlib=libc++ -fobjc-arc -fblocks \
  -mmacosx-version-min=13.0 -O2 -g -Wall -Wextra -Wno-unused-parameter \
  src/Main.mm -framework AppKit -framework AVFoundation -framework CoreMIDI \
  -framework CoreGraphics -framework CoreFoundation -framework Foundation \
  -o "$app/MacOS/Maschine+ emulator"
cp Info.plist "$app/Info.plist"
printf 'Built %s\n' "$PWD/out/Maschine+ emulator.app"
