#!/bin/sh
# Apply only to a disposable QEMU source tree.
set -eu
src=${1:?pass QEMU 11.2.0 source directory}
usb="$src/hw/usb"
test "$(cat "$src/VERSION")" = "11.2.0"
test -f "$usb/meson.build"
cp "$(dirname "$0")/../../sdk/AudioBus.h" "$usb/mpe-audio.h"
cp "$(dirname "$0")/maschine-plus.c" "$usb/maschine-plus.c"
if ! grep -Fq "'maschine-plus.c'" "$usb/meson.build"; then
    printf "\nsystem_ss.add(when: 'CONFIG_USB', if_true: files('maschine-plus.c'))\n" >> "$usb/meson.build"
fi
