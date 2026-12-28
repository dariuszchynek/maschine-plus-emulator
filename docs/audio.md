# Audio measurements

Use a quiet monitoring level. The Mac tests own a temporary app and sample directory. Close other Maschine+ emulator sessions. The guest tests require the local image and device from [guest setup](guest.md). Start in the repository root. No private guest files are needed for the portable queue checks or the Mac pulse test.

## Separate the layers

1. Run `sh tests/check.sh`. The C++ tests cover channel order, cursor wrap, overrun and starvation recovery, and a simulated minute each at +500 and −500 ppm. A synthetic pass does not measure a device.
2. On macOS, run `python3 -B tests/bridge.py`. A diagnostic producer sends silence interleaved with 24 low-level single-packet pulses, first through the legacy socket and then through shared memory. The time spans packet creation to the end of the first render callback containing signal. The guest and DAC are excluded. Compare observed counts, median, 95th percentile, underruns and dropped frames. Do not compare percentiles when pulses are missing.
3. Run `python3 -B tests/usb_rate.py "$IMAGE" --binary "$QEMU" --bios "$BIOS"`. The isolated guest writes digital silence through libasound to the USB device for eight seconds of guest time. The printed nominal rate divides received USB frames by eight. Buffered frames and the guest clock make this an approximate throughput check. It excludes the demonstration synthesizer and host playback.
4. Use the load sweep below. In the native inspector, use the label SHARED PCM to confirm the new path. Inspect the guest System view for mixer load, latency and XRUNs.

## Load sweep

Use a fresh output name per run. These commands create ignored directories under evidence/audio06. They do not write to the source image. Keep the CPU and background load stable and run one scenario at a time.

```sh
export MPE_PROFILE_BATCH=1
python3 -B tests/audio_profile.py native local
MPE_AUDIO=legacy python3 -B tests/audio_profile.py guest old "$IMAGE" --binary "$QEMU" --bios "$BIOS" --lab
python3 -B tests/audio_profile.py guest shared-test "$IMAGE" --binary "$QEMU" --bios "$BIOS" --lab
python3 -B tests/audio_profile.py hybrid monitor "$IMAGE" --binary "$QEMU" --bios "$BIOS" --lab
```

With batching, one panel command triggers the whole group. Without it, each pad has its own synchronous IPC call. Keep these cases separate. The sweep holds 1, 4, 8 and 16 pads at raw velocity 700 for roughly 2.5 seconds, releasing for three seconds between groups. Check the guest serial log for 29 presses and releases. An overloaded guest can play the tail of an earlier note. If USB activity predates the first HID read, it cannot establish the latency of the new gesture.

The guest mode plays NI demo audio. Hybrid keeps the guest and panel running, while the Mac sample bank supplies the sound. Native runs that bank independently. The last two modes bypass the guest audio queue, so their USB underrun counters are not evidence of glitch-free guest playback.

### Reading results.json

- `first_hid_us`, `first_usb_us` and `first_render_us` are relative to the test trigger on the host monotonic clock. They mark a guest HID read, a nonzero packet on channels 1–2 and a callback containing signal. A zero value means unavailable. The coarse polling time includes control IPC and should not be used to estimate audio latency.
- `usb_frames`, `signal_frames`, `frames`, `underruns`, `dropped_frames` and `clipped_frames` are deltas during each hold. `usb_fps` divides by measured wall time. Silence still counts towards USB throughput.
- `usb_packets` and `max_gap_us` are cumulative for the session. `target` and `ppm` are instantaneous. The cumulative silent_trim count records skipped digital silence on all four channels, separately from discarded frames. Shared queue counters cover the selected output only. They are also available through mp_meters.

Lab experiments can set MPE_LAB_CORES to 1, 2 or 4, MPE_TCG_CACHE to 64, 128 or 512 MiB and MPE_LAB_BUFFER to 256, 512, 1024, 2048, 4096 or 8192 frames. The default uses two cores, QEMU's automatic cache size and 2048 frames. Changing the ALSA buffer changes the nominal delay as well as starvation behavior. Always check that the guest responded to all inputs. A large number of rendered frames on its own can be misleading.
