#!/bin/sh
set -eu
cd "$(dirname "$0")"
mkdir -p out
case "$(uname -s)" in
  Darwin) mode=-dynamiclib ;;
  Linux) mode=-shared ;;
  *) echo "Use a macOS or Linux C++20 toolchain." >&2; exit 1 ;;
esac
"${CXX:-c++}" -std=c++20 -Wall -Wextra -O2 -fPIC "$mode" src/Headless.cpp -o out/panel.so
