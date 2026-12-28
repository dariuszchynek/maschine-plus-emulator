# Using Maschine+ emulator

Use this repository to develop and verify system software, panel behavior and mods for Maschine+. Keep the panel free of logos and project titles. Identify the app in the window title and documentation. Audio and MIDI serve as diagnostics.

## Pick the smallest environment that answers the question

| Change | Entry point | Evidence |
| --- | --- | --- |
| Pad mapping, controls, LED addressing | `src/Panel.hpp`, `src/Face.hpp`, `devices/panel.py` | Synthetic reports and decoded state |
| Native mod or display prototype | `src/Firmware.hpp`, [first mod](docs/first-mod.md) | Native LCD captures and event sequence |
| USB display or Linux driver interaction | `devices/display.py`, `vm/panel_vm.py`, `vm/qemu/maschine-plus.c` | Guest response, LCD update and serial output |
| Automation | `mcp/server.py`, `mcp/headless.py`, `src/Endpoint.inc` | Tool discovery, valid calls and invalid input handling |
| Host audio or guest transport | `sdk/AudioBus.h`, `sdk/SharedAudio.hpp`, `src/Host.inc` | [Audio measurements](docs/audio.md) |

Read the relevant code and inspect the working tree before changing it. Preserve unrelated work. Follow the operator's permissions for builds, launches, tests and external actions. Run commands from the repository root.

## First headless session

Use a C++20 compiler and Python 3.9+. No guest files are needed.

```sh
sh build-headless.sh
python3 -B tests/headless.py
```

For an MCP client, use `python3 -B mcp/server.py --headless` as a stdio server. It waits for one JSON-RPC message per line. Keep one process alive across the actions. Discover tools with `tools/list`. The available set depends on the backend. Use the [Codex](mcp/codex.example.toml) or [Claude](mcp/claude.example.json) template with an absolute path and add `--headless` to the argument list. Keep the actual client configuration private.

### Reproduce a pad event

On an idle panel, read `mp_state` with `{}` and save its `seq` as N. Use the following tool arguments in order.

| Tool | Arguments | Check |
| --- | --- | --- |
| `mp_pad` | `{"pad":1,"action":"down","value":3000}` | `mp_state.velocity[0]` is 3000 |
| `mp_pad` | `{"pad":1,"action":"pressure","value":1200}` | `mp_state.pressure[0]` is 1200 |
| `mp_pad` | `{"pad":1,"action":"up","value":0}` | Both return to zero |
| `mp_events` | `{"since":0}` when N is zero, otherwise substitute N | Three events in a quiet session, `lost` is false |

Release held controls even if a check fails. If history overflowed, repeat with shorter polling intervals. Capture both sides of a transition. A state change in the host alone does not establish a guest response.

## Native panel and guest

On macOS, build with `sh build.sh` and launch `open "out/Maschine+ emulator.app"`. Run `python3 -B mcp/server.py` without `--headless` to attach to that window. The headless backend is independent and does not execute AppKit firmware hooks. For native prototypes use `mp_capture` with target `left`, `right`, `panel` or `inspector`. Save local evidence under `evidence/`.

For Linux guest work, follow [guest setup](docs/guest.md). The supported importer checks the official MAS 2.4.0 Developer Image. Rebuild the custom QEMU device after editing its C source or shared ABI. Use the same header on both sides. A stock QEMU lacks `usb-maschine-plus`.

- Start Demo Lab for a short boot. Its right display is a host monitor. Use the full Developer Image for systemd and both guest LCDs.
- In Lab started from the menu, release all controls before saving or restoring a checkpoint. Stopping the VM discards the checkpoint and all guest disk writes. A native `mp_checkpoint` only saves panel state.
- For optional VM control, see [MCP configuration](docs/development.md). Keep VM control opt-in. Avoid stopping or resetting somebody else's session.
- Keep the guest offline and use disposable images. Do not mount a host directory, pass through a physical device or write a physical disk as part of these tests.

## Validate and report

Run `sh tests/check.sh` for the portable suite and macOS build. Use [the test matrix](docs/testing.md) to choose additional checks. Close existing windows before tests that own a GUI. For a regression, record the starting state, exact input, expected result and observed result. Distinguish source review, build, headless tests, native GUI, guest execution and physical hardware. State what remains unverified.

Only commit source, documentation and synthetic fixtures. Keep personal mods, host paths, credentials, local MCP settings, SDKs, firmware, disk images, samples, recordings, screenshots and logs out of public commits. Review `git diff --cached --stat` and `git diff --cached --check` before publishing. See [CONTRIBUTING.md](CONTRIBUTING.md) for licenses and reporting.
