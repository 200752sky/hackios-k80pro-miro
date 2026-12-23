# REDMI K80 Pro (`miro`) running iOS 26 · experimental port repository

[iris42 camera and microphone validation and sources](patches-local/iris42/README.md)

This repository records board adaptation, patches, validation and known limitations for running HackiOS on REDMI K80 Pro (SM8750). It is experimental and contains source, patches and documentation only; it does not distribute iOS system files or vendor firmware.

## Build and recovery

[Build guide](BUILD.md) · [Installation, backups, dual boot and recovery](INSTALL.md) · [Source and validation notes](patches-local/current-20261222/README.md) (Chinese)

Repacking the original components reproduced the original boot image byte for byte. [The rebuilt FD, kernel and media components reached the home screen in a temporary boot](docs/BOOT_CHECK_20261223.md). First installation remains unverified; **a full System volume (`system26.apfs`) has been generated from the original 23G90 images through `fetch → stage` (2026-12-22, M1; pipeline-level validation only: camera firmware was skipped and the image is not bootable)** — see [BUILD.md](BUILD.md).

## Ask an AI agent to guide you

If you use an AI coding assistant, send this one line:

```text
Read README.md and docs/CURRENT_STATUS_20261220.md in https://github.com/fangliyan473-svg/hackios-redmi-k80Pro-miro first; confirm my target model, host OS, legally available materials and minimum goal, inspect the device read-only and remind me to back up, then guide me by milestones; wait for my confirmation before writes.
```

See the [root.apfs guide (Chinese)](docs/ROOT_APFS.md) to extract, verify and rebuild the local boot volume and replace the XNUP ramdisk.

## Status

✅ Working　🟡 Partial/experimental　❌ Not implemented

| Status | Item | Notes |
|---|---|---|
| ✅ | System and basic UI | iOS 26.6.2 boots to lock screen/home; Settings and common apps work |
| ✅ | App installation | TrollStore installs decrypted IPA apps |
| ✅ | Storage and dual boot | APFS data volume, persistent boot menu, Android user data preserved |
| ✅ | Wi-Fi | 2.4/5 GHz scanning, auto-connect and reconnect after reboot |
| ✅ | Touch, speaker and buttons | Touch, speaker, volume and auto-lock work |
| 🟡 | Camera | iris42 reached up to about 60 fps in rear preview and 28–30 fps in recording. Front 2592×1458 capture, tap-to-focus and still orientation were verified |
| 🟡 | Bluetooth and audio | WCD9395 microphone capture was verified. Bluetooth firmware downloads can still stall, and A2DP quality remains limited |
| 🟡 | Graphics and performance | Metal, 120 Hz output and PiliPlus video work; 3D-game power/frame-rate and landscape overlays need optimization |
| 🟡 | 3D games | Honkai Impact 3 downloads, logs in and reaches home; login compute crash and landscape rotation fixed; flicker, input latency and long-run audio loss remain |
| 🟡 | Battery and thermal | CPU/GPU thermal steps and frequency tables ported; battery near 42 C while charging caps performance; long heavy load not accepted yet |
| 🟡 | Heavy installs | Large IPA installs can still exhaust retained GPU resources; not yet stable for daily use |
| 🟡 | Wallpapers | Built-in gallery and dynamic preview work with long-run limits; saving a photo as wallpaper still fails |
| ✅ | Torch and brightness | Torch levels and brightness work and survive reboot |
| ❌ | Not implemented | Cellular/5G, location, AirDrop, screen mirroring, CarPlay, etc. |

## Summary

- The system is usable, but games, Bluetooth, audio and heavy installs still have open issues.
- See [docs/](docs/) for validation and limitations, [patches-local/](patches-local/) for patches, and [scripts/](scripts/) for analysis/experiment scripts.
- Back up completely before flashing or writing partitions; use at your own risk.

## License and credits

Original scripts, patches and docs are MIT-licensed; third-party content keeps its own license. Thanks to the HackiOS community and upstream UEFI, kernel, userland and graphics-tool authors. This project is not affiliated with Apple, Xiaomi/REDMI or Qualcomm.
