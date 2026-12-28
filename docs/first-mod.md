# First panel mod

This example makes the left LCD react to pad 1 in the macOS simulator. It runs in the native panel process. No guest or physical hardware is involved.

In [src/Firmware.hpp](../src/Firmware.hpp), replace the empty `installFirmware` function with the following code. Leave `firmwareAudio` unchanged.

```cpp
inline void installFirmware(mp::Panel& panel) {
    panel.onInput = [](mp::Panel& p, const mp::Event& e) {
        if (e.name != "PAD1 HIT" && e.name != "PAD1 UP") return;
        static mp::Frame frame;
        frame.fill(e.name == "PAD1 HIT" ? 0x008850 : 0x101419);
        p.setFrame(0, frame);
    };
}
```

Build and launch from the repository root.

```sh
sh build.sh
open "out/Maschine+ emulator.app"
```

1. Press and hold pad 1 with the mouse. The left LCD should turn green.
2. Release the pad. The display should turn dark. The right monitor remains available.
3. Open the inspector with Command-I. Check that the input history includes `PAD1 HIT` and `PAD1 UP`.
4. To automate the same check, connect the native MCP adapter, send the pad actions in [AGENTS.md](../AGENTS.md) and call `mp_capture` with target `left` after each edge. Check the image before sending the next action.

The host installs the hook at startup and after reset. Remove the example and rebuild before checking the default diagnostics or attaching a guest that owns both displays. Keep project-specific prototypes in a private working copy.
