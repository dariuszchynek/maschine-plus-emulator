# Contributing to Maschine+ emulator

Build and run `sh tests/check.sh` before proposing a change. The portable checks use synthetic reports and do not require a developer image. See [the test matrix](docs/testing.md) for additional hardware and guest checks.

Please include the operating system, architecture, toolchain and exact command used. For a control change, describe the physical action, expected report and observed response. Keep measurements on a real instrument separate from simulator results. For an audio change, distinguish frames received over USB from samples actually rendered on the host.

Submit source and synthetic tests only. Do not upload disk images, firmware, serial logs, license data, vendor code, manual artwork, user samples or private recordings. Strip personal paths and device identifiers from reports. Capture the README image from the native macOS app with `mp_capture` and target `panel` while both LCDs show local diagnostics. Save it as `docs/panel-macos.png`. Keep private captures out of contributions.

Changes to the panel, SDK, adapters and tests use Apache-2.0. Changes under vm/qemu use GPL-2.0-only. Only contribute work you can provide under the applicable license.
