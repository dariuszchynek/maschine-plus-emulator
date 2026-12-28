# Building and booting the guest

Use a private working directory. Commands below run from the source root. The local directory is ignored by Git. Keep your image and VM artifacts out of any public source archive.

## 1. Prepare the guest

Obtain the MAS 2.4.0 Developer Image for MAS_STA_BOARD_v1 from [Native Instruments](https://docs.native-instruments.com/online-guides/maschine-plus-manual/en/maschine-plus-lab). Use the compressed WIC. Do not select a physical drive, a recovery image or an installed system.

The importer requires Python 3.9+ and debugfs from e2fsprogs. Put debugfs on PATH or use the standard Apple Silicon Homebrew location. Allow about 24 GiB of temporary space on a filesystem without sparse-file support.

```sh
mkdir -p local
export IMAGE="$PWD/local/guest"
python3 vm/nativeos.py prepare "$IMAGE" --archive /path/to/developer.wic.bz2
```

Preparation accepts one specific archive SHA-256, listed in [nativeos.py](../vm/nativeos.py). It decompresses the image into a new directory, extracts the Linux kernel with a read-only debugfs command and checks its SHA-256. It does not mount a volume, run guest executables on the host or call a disk writer. If a download differs, verify its provenance and version before using it. A digest identifies the tested file and does not authenticate the publisher.

Optional smoke boot with an existing upstream QEMU on PATH:

```sh
python3 vm/nativeos.py system "$IMAGE"
```

This checks Linux startup over the serial console without a panel. Use Ctrl+C to exit. Continue below for actual HID, LCD, audio and MIDI.

## 2. Build the virtual device

Use the [QEMU 11.2.0 release archive](https://download.qemu.org/qemu-11.2.0.tar.xz). The build script checks its hash, extracts into a new directory, adds the GPL device, configures only x86_64-softmmu and builds locally. It does not replace system QEMU. The tested host had Apple command-line tools, Ninja, pkg-config, GLib, pixman, zlib, libfdt and Python 3.12. QEMU's build dependencies vary by host. Its configuration log reports missing requirements.

```sh
python3.12 -m venv local/deps
local/deps/bin/python3 -m pip install 'setuptools>=70,<81' wheel
PYTHON="$PWD/local/deps/bin/python3" sh vm/qemu/build-local.sh /path/to/qemu-11.2.0.tar.xz local/engine
export QEMU="$PWD/local/engine/build/qemu-system-x86_64"
export BIOS="$PWD/local/engine/qemu-11.2.0/pc-bios"
```

The final line from the build should name `usb-maschine-plus`. A standard QEMU executable does not include that device.

## 3. Optional EFI support

Direct and Lab boot do not need EFI files. For the EFI path, place the following uncompressed files in the private image directory. The launcher checks both hashes before starting.

| Name in image directory | Source |
| --- | --- |
| edk2-code.fd | edk2-x86_64-code.fd from QEMU 11.2.0 |
| edk2-vars.fd | [edk2-i386-vars.fd.bz2](https://github.com/qemu/qemu/blob/v9.2.0/pc-bios/edk2-i386-vars.fd.bz2) from QEMU 9.2.0, decompressed |

The second file is a blank variable-store template. It was missing from the tested QEMU 11.2.0 installation. Use a copy of that template, never the variables from a physical machine.

```sh
bzip2 -dc "$BIOS/edk2-x86_64-code.fd.bz2" > "$IMAGE/edk2-code.fd"
bzip2 -dc /path/to/edk2-i386-vars.fd.bz2 > "$IMAGE/edk2-vars.fd"
```

The VM starts the unmodified developer USB loader. Barebox sees the partition as usbdisk0.1 but reports an unknown boot source. The adapter waits for that exact failure, supplies the partition name in the current barebox session and invokes its application boot entry. This step is assisted. The launcher does not write EFI settings on the host. Both the virtual variable store and WIC use disposable overlays.

## 4. Start and stop

On a Mac, build the app and configure its NativeOS menu.

```sh
sh build.sh
python3 vm/configure.py "$IMAGE" --binary "$QEMU" --bios "$BIOS"
open "out/Maschine+ emulator.app"
```

Choose a mode from NativeOS. A full boot can take several minutes on Apple Silicon. Check `out/NativeOS.log` if it stalls. The menu uses absolute local paths from `out/VM.plist`. Reconfigure after moving the source tree. Keep the application next to that file. Only use settings you generated yourself.

Alternatively, start a fresh macOS session from the terminal. Close other Maschine+ emulator windows first.

```sh
python3 vm/start.py "$IMAGE" --binary "$QEMU" --bios "$BIOS"
```

Add either `--lab` or `--efi` to change the boot path. Use `--card /path/to/card.img` to attach a regular, sector-aligned raw file as a second USB storage device. The guest sees disposable writes. The card file is never a directory shared with the host. Use a trusted local image.

For the optional Qt frontend, replace `vm/start.py` with `vm/desktop.py`. For an already running native window use `vm/panel_vm.py`. The bridge uses a private Unix socket, no TCP listener, no host network adapter, no host filesystem mount and no USB passthrough. Use only a trusted guest. Isolation is not a guarantee against bugs in the emulator.

Stop from the menu, close the owned window or interrupt the launcher. **All guest changes are discarded**, including files saved under /data and writes to the extra card. No guest state persists after exit.

## 5. Lab checkpoints

When launched from the Mac NativeOS menu, Demo Lab adds a QEMU monitor on a private temporary Unix socket. Saving pauses the CPUs, drains panel output, and creates a single internal snapshot in the disposable disk overlay. It includes guest RAM and virtual hardware. The panel retains its display, LED and input state in memory. A new save replaces the previous checkpoint. A restore rewinds guest disk writes as well.

Release the pads, buttons and strip first. Stop other MIDI and MCP input while saving or restoring. Wait for the window title to confirm the operation. For audio comparisons turn monitoring off before restoring. Host audio queues, event counters, MIDI destinations, serial logs and host files are outside the snapshot. The host clock keeps running. After a restore allow the guest audio stream to settle.

This is experimental and limited to Lab without an extra card. Direct system and EFI mode, the terminal launcher and Qt do not expose the menu operations. The headless rollback test uses the same QEMU mechanism with unchanged starting controls. If the QEMU operation fails, the adapter exits and the temporary session is discarded.
