# Maschine+ emulator

An independent, open-source emulator for developing and testing **Maschine+ system software, drivers and mods**. Prototype a display, inspect a USB report or replay a failing control sequence before testing on hardware.

The C++ panel models 84 interactive areas, 103 LED addresses and two 480 × 272 LCDs. A custom QEMU device connects it to an offline Linux guest. Audio and MIDI are available for diagnostics.

![Maschine+ emulator on macOS with the native AppKit panel and both diagnostic displays](docs/panel-macos.png)

## Choose a workflow

| Goal | Start here |
| --- | --- |
| Test a pad, encoder or HID change without a GUI | Run the portable checks below. See [the panel model](src/Panel.hpp). |
| Prototype a display or control handler on macOS | [First panel mod](docs/first-mod.md) uses the native firmware hooks. |
| Boot Linux and test driver interaction | [Guest setup](docs/guest.md) covers the developer image and QEMU build. |
| Automate a reproduction with a coding agent | [AGENTS.md](AGENTS.md) has a complete MCP example and validation steps. |
| Compare reports with a physical unit | [USB model and trace comparison](docs/usb.md) describes the wire format and limits. |

## Quick start without firmware

From the repository root, use a C++20 compiler and Python 3.9 or newer. On macOS, install the Apple command-line developer tools first.

```sh
sh tests/check.sh
```

This builds the headless backend and checks controls, LCD decoding, audio queues, isolation settings and the MCP adapter. On macOS it also builds the app. No account, device or vendor image is required for these checks.

```sh
# macOS
open "out/Maschine+ emulator.app"
```

The optional Qt panel requires Qt Widgets 5.15 or 6 and pkg-config. Build with `sh build-desktop.sh` and launch with `python3 -B vm/desktop.py`. The app, headless backend and Qt preview have been exercised on Apple Silicon. Windows and Linux desktop operation are unverified.

## Scope

The supported guest is **NativeOS MAS 2.4.0 Developer Image** for MAS_STA_BOARD_v1. Supply your own copy. The importer validates this specific release. It does not import arbitrary custom firmware. The developer image runs NI's hardware demo and omits the factory Maschine 3 application, plug-ins and sound library.

Guest disks use disposable overlays. The emulator does not model physical eMMC, the full boot firmware, audio input, watchdog behavior or cycle-accurate timing. Verify hardware-dependent changes on a real instrument separately. No vendor image, device dump, example program or SDK is included.

## NativeOS guest

Follow [Building and booting the guest](docs/guest.md) to prepare your own image and build the optional QEMU device. Once configured, restart the application and open **NativeOS**.

| Menu action | Boot path |
| --- | --- |
| Start Developer Image | Direct kernel boot with systemd. The demo uses the left display and the Linux console uses the right. |
| Start Demo Lab | Minimal guest, original demo with a 2,048-frame buffer. The right display is a local monitor. |
| Start via EFI and barebox | EDK II, developer USB loader, original kernel, systemd. Requires the optional EFI files. |
| Save / Restore Lab checkpoint | One temporary snapshot of the running Demo Lab and panel. |
| Stop VM | Ends the process and discards all guest disk changes. |

For a checkpoint, start **Demo Lab** from the NativeOS menu. Wait until the demo is ready, let go of all controls and choose **Save Lab checkpoint**. Wait for confirmation in the title bar. Change pages or turn a knob, then choose **Restore Lab checkpoint**. Restoring discards later changes inside the guest. The checkpoint expires when the VM stops. See [limitations](docs/guest.md).

Attaching or disconnecting the guest switches audio off. Enable **Simulator → Audio preview** after connecting to listen to guest channels 1–2. To hear your Mac sample bank while still triggering the guest LEDs and displays, also enable **Simulator → Monitor local pads during VM**. This switches the sound source to the local sampler. Guest audio counters continue to update. The choice resets on disconnect.

The virtual machine uses TCG on Apple Silicon. The macOS build uses a [shared-memory audio bridge](docs/audio.md) when paired with the current QEMU device. Rebuild both parts after upgrading. Audio is **experimental**. The guest and host can underrun, especially with several voices playing. A displayed ALSA buffer length does not measure pad-to-speaker latency. Use the USB and host counters to distinguish guest stalls from playback problems.

## Inspect the panel on macOS

Use a C++20 toolchain with the macOS SDK and Python 3.9 or newer.

```sh
sh build.sh
open "out/Maschine+ emulator.app"
```

- Click a pad near its upper edge for a hard hit. Drag vertically to change pressure. The keyboard rows `1234`, `QWER`, `ASDF` and `ZXCV` map top to bottom. Hold Shift for a modifier. Space plays and Escape stops.
- Drag an encoder vertically or scroll over it. The center and outer sectors of the 4D dial are separate buttons. Option-drag turns it without clicking.
- **Simulator → Audio preview** starts with a small diagnostic bank. For your own samples, use mono WAV files at 48 kHz, up to 10 seconds each. Name them `PAD01.wav` through `PAD16.wav` in `~/Library/Application Support/Maschine+ emulator/SD`. Toggle audio off and on to reload. Unsupported or absent files fall back to the diagnostic bank.
- **Simulator → Virtual MIDI input** exposes a Maschine+ emulator destination. Notes 36–51 trigger the pads. Polyphonic pressure and note-off are supported.
- **Simulator → Toggle Inspector** (⌘I) shows both LCDs, recent inputs, audio levels, clipping, queue length and underruns. The inspector stays independent of the panel window.

Audio and MIDI start disabled. Set `MPE_SD` before launch to use a different local sample directory. The VM never sees that directory.

## Developer references

- [Firmware hooks, MCP, recording and replay](docs/development.md)
- [Test matrix](docs/testing.md) and [audio measurement procedure](docs/audio.md)
- [Contribution guidelines](CONTRIBUTING.md)

## Source and attribution

Maschine+ emulator sources are offered under [Apache-2.0](LICENSE) except for the QEMU integration under [vm/qemu](vm/qemu/COPYING), which is GPL-2.0-only. The small [shared ABI header](sdk/AudioBus.h) may be used under either license. QEMU is a separate process. The optional Qt frontend links against the user's Qt installation. See [NOTICE](NOTICE).

This is an unofficial project. It is not affiliated with or endorsed by Native Instruments or inMusic. Maschine and Native Instruments are trademarks of their respective owners. Use the vendor's [Maschine Plus Lab](https://docs.native-instruments.com/online-guides/maschine-plus-manual/en/maschine-plus-lab) to obtain the developer image and review its terms.
