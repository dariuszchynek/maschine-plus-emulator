# Virtual USB panel

The optional device in [vm/qemu](../vm/qemu) is a QEMU 11.2.0 system device. Its descriptors are a functional model. The interface numbers, synthetic serial number and combined audio/MIDI topology are project choices. The guest sees a virtual high-speed USB device with vendor/product ID 17cc:1820 on an xHCI controller. No physical device is opened.

| Interface | Endpoints | Function |
| --- | --- | --- |
| 0 | 81 IN, 01 OUT | Vendor HID reports, interrupt, 64 bytes max |
| 1 | 02 OUT | Vendor display bulk, subclass bd |
| 2 | Control | USB Audio Class 1 |
| 3 | 03 OUT, alternate 1 | 4 × signed 32-bit LE, 48 kHz, synchronous, 48 frames per packet |
| 4 | 04 OUT, 84 IN | One bidirectional USB MIDI cable |

## Direction and transport

The host creates a private directory and a Unix stream socket per VM. Only the local QEMU process needs its path. No network backend is configured. For transfers over the socket the device sends one byte for the endpoint and a three-byte big-endian length followed by each OUT transfer. The host rejects transfers above 1 MiB. In the reverse direction each packet occupies 64 bytes. IDs 01 and 02 carry controller and pad data. Tag 7f wraps a four-byte MIDI packet for the separate endpoint. The tag is private to the simulator.

HID GET_REPORT 0101 supplies the initial control state. A standalone command from the application enables forwarding of subsequent input. Results describe the demo handshake on the developer image. Timing, electrical response, MCU boot and all command modes remain outside the model.

The display decoder checks the target, rectangle, pixel count and trailer. A validated window updates the appropriate big-endian RGB565 buffer in place. The frontend receives the newest complete buffer at most 30 times per second per display. This coalesces intermediate LED and pixel changes. A single screenshot cannot measure PWM or LED duty cycle.

For the native macOS host, the optional QEMU device writes endpoint 03 directly to the shared ring defined by [AudioBus.h](../sdk/AudioBus.h). It creates a new file with mode 0600 in the VM’s private temporary directory. The native app checks ownership, permissions, size and ABI before mapping. The adapter unlinks the file after both endpoints attach. Python reads channel peaks and frame counts for diagnostics. Only the producer and the CoreAudio callback access sample values. No shared-memory path is passed into Linux.

Preview routes channels 1 and 2 at −20 dB. The SPSC ring holds 16,384 four-channel frames. The consumer starts at a target reserve of 512 frames plus a render quantum. Under continuous load the reserve adapts between 128 and 1,024 frames. Short bursts can start with less data after 1,024 callback frames of waiting. Rate correction is limited to ±1,500 ppm. During a burst the consumer can shorten leading silence if every channel is exactly zero. The scan is bounded at 4,096 frames per callback. Very old queued data is discarded to avoid growing latency. Corrections can compensate small clock drift, not a guest running much slower than real time. Starvation, discarded data and guest ALSA XRUNs are separate measurements.

Qt and headless sessions retain the socket path. They do not play audio on the host. For comparison set `MPE_AUDIO=legacy` in the environment of the native adapter. This routes PCM through the display loop at up to 30 Hz, with a 3,072-frame prebuffer and a timeout for short bursts. Older device builds without the shared endpoint use the same fallback. See [measurements](audio.md) for reproduction steps.

## Comparing hardware

Use a private trace with a single line containing the word TRACE, a space and base64-encoded zlib data. Each decompressed record has one length byte and a pad report including ID 02. Keep traces outside the repository. Run the following after building the headless backend.

```sh
python3 tools/compare_trace.py /path/to/private.txt
python3 tools/trace_vm.py /path/to/private.txt "$IMAGE" --binary "$QEMU" --bios "$BIOS" --lab
```

The first command compares the actual wire triples with events re-encoded in the C++ core. It counts contact transitions and pressure outside a held pad separately. The second injects the original pad reports into the guest at a fixed polling cadence. It preserves grouping and order, pads short reports to 64 bytes, and saves the guest's Pads view under evidence/wire. In Lab mode the serial log must match every hit and release in order, including pad numbers and rounded velocity percentages. To recheck a saved run use `python3 tools/verify_wire.py /path/to/private.txt evidence/wire/serial.log`. Neither method reproduces the original wall-clock performance.

## Limits

The HID queues have 256 slots each. Overflows in the host event history abort the bridge. The emulated device can discard packets if a client floods an endpoint without a guest reader. The virtual SD option is USB mass storage with disposable writes. The native SD directory is never mounted into Linux. The VM does not implement a physical watchdog, eMMC, audio inputs, device activation or CPU-cycle timing. Do not rely on the model for physical latency measurements.
