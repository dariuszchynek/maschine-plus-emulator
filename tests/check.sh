#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
sh build-headless.sh
"${CXX:-c++}" -std=c++20 -Wall -Wextra -pedantic tests/core.cpp -o out/core
out/core
"${CXX:-c++}" -std=c++20 -Wall -Wextra -pedantic tests/shared.cpp -o out/shared
out/shared
"${CXX:-c++}" -std=c++20 examples/oneshot.cpp -o out/oneshot
out/oneshot > out/hit.f32
test "$(wc -c <out/hit.f32 | tr -d ' ')" = 48000
python3 -B tests/headless.py
python3 -B tests/display.py
python3 -B tests/isolation.py
if [ "$(uname -s)" = Darwin ]; then
    sh build.sh
    xcrun clang++ -std=c++20 -O2 -dynamiclib tests/packet.cpp -o out/packet.so
    xcrun clang++ -std=c++20 -fobjc-arc tests/midi.mm -framework CoreMIDI -framework Foundation -o out/midi-check
fi
