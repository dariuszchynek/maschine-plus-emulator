#!/bin/sh
# Build inside a new private work directory. No change to system QEMU.
set -eu
umask 077
here=$(cd "$(dirname "$0")" && pwd)
archive=${1:?pass qemu-11.2.0.tar.xz then a new work directory}
work=${2:?pass a new work directory}
python=${PYTHON:-python3}
"$python" - "$archive" <<'PY'
import hashlib,sys
h=hashlib.sha256()
with open(sys.argv[1],"rb") as f:
    for chunk in iter(lambda:f.read(1048576),b''):
        h.update(chunk)
if h.hexdigest()!="baae6eac4a6dbeffaff194e23f0fe7f72514480071bb2d0f0e9b70c3b4aaded5":
    raise SystemExit("Expected the original QEMU 11.2.0 release archive")
PY
mkdir "$work"
tar -xf "$archive" -C "$work"
sh "$here/integrate.sh" "$work/qemu-11.2.0"
mkdir "$work/build"
python=$("$python" -c 'import sys;print(sys.executable)')
cd "$work/build"
../qemu-11.2.0/configure --python="$python" --target-list=x86_64-softmmu \
    --disable-docs --disable-werror --disable-tools --disable-guest-agent \
    --disable-download --disable-cocoa --disable-gtk --disable-sdl --disable-pvg \
    --disable-hvf --disable-libssh --disable-slirp --disable-libusb --disable-vde --disable-plugins
ninja -j"${JOBS:-4}" qemu-system-x86_64
./qemu-system-x86_64 -device help | grep -F usb-maschine-plus
