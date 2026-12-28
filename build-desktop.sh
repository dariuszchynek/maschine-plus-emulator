#!/bin/sh
set -eu
cd "$(dirname "$0")"
mkdir -p out
if [ "$(uname -s)" = Darwin ]; then
    mode=-dynamiclib
    export PKG_CONFIG_PATH="${PKG_CONFIG_PATH:-}:/opt/homebrew/opt/qt@5/lib/pkgconfig"
else
    mode=-shared
fi
if pkg-config --exists Qt6Widgets; then qt=Qt6Widgets; else qt=Qt5Widgets; fi
pkg-config --atleast-version=5.15 "$qt"
"${CXX:-c++}" -std=c++20 -Wall -Wextra -O2 -fPIC "$mode" -DMPE_QT src/Headless.cpp -o out/desktop.so $(pkg-config --cflags --libs "$qt")
