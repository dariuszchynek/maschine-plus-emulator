# Test matrix

All commands assume the source root. The VM tests use the three shell variables from [guest setup](guest.md). Use one GUI session at a time. Disable other MIDI senders and begin with a low monitoring level. Tests write local evidence under the ignored evidence directory. Keep those files private, especially serial logs, SD paths and guest screenshots.

## Portable and native checks

```sh
sh tests/check.sh
python3 -B tests/native.py
```

The first command builds the portable model and checks HID, counter wrap, LED addressing, event overflow, mixing, LCD window bounds, short audio bursts, offline drive arguments, trace mismatch detection and headless MCP. On macOS it also builds the app and virtual MIDI sender. The second command is macOS-only. It starts an isolated app with a temporary sample directory, drives the controls, checks MCP, records and replays inputs, sends MIDI, exercises audio and captures PNGs. It refuses to attach to an existing app with a different SD directory. Audio checks count rendered samples, not acoustic output.

For the optional Qt panel:

```sh
sh build-desktop.sh
QT_QPA_PLATFORM=offscreen python3 vm/desktop.py --preview
QT_QPA_PLATFORM=offscreen python3 vm/desktop.py --preview "$IMAGE" --binary "$QEMU" --bios "$BIOS" --efi
```

The first preview writes evidence/desktop.png. The second waits for the original demo to send a new display window and a pad LED response before writing evidence/desktop-vm.png.

For the two-path pulse comparison, ALSA silence test and 1/4/8/16 pad sweep see [audio measurements](audio.md).

## Guest acceptance

```sh
python3 tests/usb.py "$IMAGE" --binary "$QEMU" --bios "$BIOS"
python3 tests/guest.py "$IMAGE" --binary "$QEMU" --bios "$BIOS" --headless --lab
python3 tests/guest.py "$IMAGE" --binary "$QEMU" --bios "$BIOS" --headless --efi
python3 tests/guest.py "$IMAGE" --binary "$QEMU" --bios "$BIOS"
python3 tests/menu.py efi
python3 tests/menu.py lab
python3 tests/rollback.py "$IMAGE" --binary "$QEMU" --bios "$BIOS"
```

- The USB test runs the kernel and a guest shell. It verifies a 16-byte marker from a second temporary disk, a guest write visible only on the overlay, one outgoing MIDI note and a different incoming note via ALSA rawmidi.
- The demo test checks the page LED, the pressure-modulated pad LED over multiple reports, a press and release, all 16 pad positions, encoder page changes, calibrated strip lighting and a nonzero peak on each of four channels. A matching signal on four outputs is not proof of four independent voices. Inspect the saved System view for guest XRUNs and timing. A functional pass is not a real-time guarantee.
- Without --headless, the test starts a temporary native app and briefly enables attenuated preview. The log shows host output counters and the number of frames with signal.
- The menu test needs the local VM configuration. It uses the same start/stop controller as the menu and checks the transition back to native mode. It does not automate physical mouse clicks.
- The Lab menu test checks rejection with a held pad, saves the guest, changes page and encoder, restores and verifies that the hardware demo still responds to a fresh pad. The rollback test checks the headless variant. Both use a temporary QMP Unix socket.
- The firmware test covers the original developer kernel, storage and panel. It does not validate a factory Maschine application, a physical instrument or its boot firmware.

## Release boundaries

Keep the source archive separate from all images, EFI files, user recordings, screenshots, SD contents, binaries and QEMU source trees. Review licenses and marks before making a public release. The source archive includes the custom QEMU device and its license but excludes QEMU itself. A future binary distribution needs its own dependency and license review. No developer signing, notarization or hardware certification is implied.
