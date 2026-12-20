# REDMI K80 Pro (`miro`) running iOS 26 · board port and bring-up workspace

> A board-level port of the [iola1999/hackios-redmi-k90-annibale](https://github.com/iola1999/hackios-redmi-k90-annibale) K90 (`annibale`) iOS 26 stack to the **REDMI K80 Pro (SM8750, codename `miro`)**: UEFI, display panel, touch, Wi-Fi/PCIe, storage and root filesystem.
>
> **Status: iOS 26 user space is running, with a persistent dual-boot menu and expanded APFS storage (2026-12-20).** `boot_b` carries `xnuloader dual02` plus a self-contained XNUP payload: a cold boot enters a menu for iOS / Android / Fastboot without a PC. A KernelSU action switches back from Android to iOS in one tap. The iOS data container is 47.97 GiB (iOS reports **64 GiB total / about 36 GiB free**), Android `userdata` remains 168 GiB, and the independent APFS data volume `darwin_var` and `darwin_nvram` survive reboots. Camera: rear-camera photos work and front-camera preview/capture orientation is fixed; the front camera still has a grey/green colour cast and shutter latency, and switching to Video may reload SpringBoard. Full notes: [docs/CURRENT_STATUS_20261220.md](docs/CURRENT_STATUS_20261220.md), [2026-12-18](docs/CURRENT_STATUS_20261218.md), [2026-12-16](docs/CURRENT_STATUS_20261216.md), [2026-12-17](docs/CURRENT_STATUS_20261217.md). Detailed historical documents are written in Chinese. This repository is a source/patch/documentation archive only and **does not include flashable OS images, iOS system files or vendor firmware**.
>
> [中文版 README](README.md)

## Quick adaptation prompt (copy to an AI coding assistant)

> To port this work to another device, or have an AI assistant reproduce the bring-up from this repository, copy the prompt below and fill in the `<...>` fields. To reproduce K80 Pro specifically, use `REDMI K80 Pro (miro / SM8750)` as the target device.

```text
You are a senior ARM64 board bring-up and iOS kernel porting engineer. My target device is:
- Device / codename: <device codename>
- SoC / platform: <SoC model, platform family>
- Boot and storage: <bootloader, A/B or A-only, boot header version, UFS LUN/GPT, partition layout>
- Peripherals: <panel, touch, Wi-Fi/BT, other>
- Legally obtained materials I have: <IPSW/system image, firmware dump, register/DT dumps, logs, host build environment>
- Minimum goal: <e.g. UEFI log / kernel boots / reaches home screen / Wi-Fi / dual boot>

The workspace is this repository (a REDMI K80 Pro `miro` port based on K90 `annibale`). Do not assume my device is the same as K80; mark anything unknown as unknown.
Read first: README.md, docs/CURRENT_STATUS_20261220.md, docs/J123_FACTS.md, docs/K90-MIGRATION-ASSESSMENT.md, docs/MIGRATION_PLAN.md, docs/UEFI_BRINGUP_L0.md, and the latest snapshots under patches-local/.

Hard rules:
1. Evidence first: classify every claim as verified / inferred / unknown and cite logs, files, addresses or command output. Never guess register values, pins or partitions.
2. Make one minimal, single-variable change at a time and provide a rollback. Before writes to partitions, GPT, UFS or flashing, take read-only backups and verify byte counts. Never leak keys, firmware or personal data.
3. The repository archives source, patches and documentation only: never submit OS images, vendor firmware, Apple binaries, keys, absolute local host paths or local project filenames. Public docs must use generic placeholders and relative paths.
4. Stop and list risks/alternatives before uncertain destructive operations. Do not edit the bootloader, NVRAM, GPT or partition table from intuition.

Work milestone by milestone. After each milestone report: changed files, verification method, actual evidence, open issues and rollback:
M0 Hardware profile: read-only inventory of SoC, panel, touch, Wi-Fi/BT, storage, GPT and boot header; produce a diff table against K80.
M1 Boot chain: BootShim -> UEFI FD -> loader/fastboot -> DTB/panel/framebuffer; first prove display and readable logs.
M2 Kernel: CPU/SMP/PSCI/GIC, timer, watchdog, UART/log ring, framebuffer, touch; complete the loader_return/return contract and fault protection.
M3 Storage: UFS native/Auto-Hibern8, APFS mount, `darwin`/`darwin_var`/`darwin_nvram`, persistent data and panic logs; verify data, settings and NVRAM survive reboot.
M4 User space and features: launchd/injection, Metal/GPU, Wi-Fi/BT/audio, ordered by the biggest blocker and closed one at a time.
M5 Dual boot and capacity: independent boot-slot loader menu (iOS/Android/Fastboot), Android-to-iOS switch entry, offline APFS container growth (see `scripts/apfs_grow.py`), full backup and verification before online shrink and partition relocation.
M6 Wrap-up: update status docs and support table, remove local paths/filenames, provide reproduction steps, known limitations and unverified items.

First round: output only your understanding of the repo/materials, a missing-information checklist, a risk list and the M0 plan. Do not change code yet. Every later milestone must prove results with logs or hashes; never replace measurements with "should work".
```

## 1. Goal and approach

K90 (`annibale`) and K80 Pro (`miro`) share SM8750, and their Wi-Fi is in the same WCN7850 family. This project therefore reuses the K90-validated:

- SM8750 platform layer (GICv3+ITS, arch timer, PSCI/SMP, UFS, APFS/NVRAM/panic persistence)
- Adreno 830 graphics stack (Mesa/ir3 + AnnibaleMetal)
- Native ath12k + LinuxKPI Wi-Fi architecture
- Toolchain (IPSW/AEA, mkbootimg, mkapfs, IPSW profiles, prelinked kernel packaging)

## 2. Support status

✅ Supported　　🟡 Partial　　❌ Not implemented / out of scope

| Status | Feature | Notes |
|---|---|---|
| ✅ | System and basic UI | Boots iOS 26.6.2 (23G90) to lock screen/home screen; Settings and installed apps open |
| ✅ | App installation (TrollStore) | TrollStore is preinstalled and installs decrypted `.ipa` / `.tipa` packages; apps installed and used |
| ✅ | Wi-Fi | 2.4 GHz + 5 GHz dual scan merge, automatic 5 GHz association and reconnect after reboot; recovers scanning after Wi-Fi off/on. The queued-scan fix while joining is applied; startup association and scan events verified (queue stress not separately reproduced) |
| 🟡 | Bluetooth and audio | Brahma firmware download, iOS bluetoothd/HCI, LE scan, reconnect work; A2DP routing works, but **115200 UART bandwidth** still makes audio harsh (unresolved) |
| ✅ | Speaker and volume | Dual-speaker playback and volume control verified working by the user; built-in microphone recording and haptics are not separately verified yet; see the row above for Bluetooth A2DP limits |
| ✅ | Touch and buttons | Focaltech FT3683G multitouch works (1/2/3 fingers, slots 0-2 verified); buttons and auto-unlock reuse existing support |
| 🟡 | Graphics and display | 1440x3200 @120 Hz hardware rendering, Metal and hardware video decode work; PiliPlus main UI and video playback with an OpenGL ES context verified; Bilibili cached-stream + frame-pacing fix gives about 47-56 fps; no full 3D performance acceptance yet |
| ✅ | Storage and UFS | APFS root boots; UFS native (LUN 0-5) and **Auto-Hibern8** enabled; loader-return protection adds `loader_return` reason 13; independent `darwin_var` APFS data volume + persistent `darwin_nvram`; iOS expanded to 64 GiB |
| ✅ | Dual boot and boot menu | Persistent `xnuloader dual02` in `boot_b` (kernel+ramdisk+rdimage embedded); cold-boot menu selects iOS / Android / Fastboot without a PC; KernelSU module returns Android to iOS in one tap; 168 GB `userdata` and Android data preserved |
| 🟡 | Camera | Native Camera.app UI and rear-camera photos work; front preview/capture orientation fixed; front colour grey/green cast, shutter latency and Video-mode reload remain unresolved |
| ✅ | Brightness and torch | Brightness range 15–5460 matches panel readback at both ends and survives reboot (2248); Control Center torch button appears, and AVFlashlight/`/dev/annibale-torch` light at 500/1000 and turn off; EDR `MinEDRScalingFactorLimit=1` is effective with no extra 1.2x backlight requests when opening apps. See [docs/VALIDATION_20261221.md](docs/VALIDATION_20261221.md) |
| ✅ | Built-in wallpapers | fix8 passed device checks and an 8-minute dynamic-wallpaper stress watch: restored `duetexpertd`/`mobileassetd` (the latter runs once at boot) and made only IOSurface-imported render targets shader-readable; the full gallery and iOS 26 dynamic wallpaper editor load without GPU exhaustion or SpringBoard crash loops. One non-repeating boot-time `mobileassetd` secure-personalization crash report remains. See [docs/WALLPAPER_BUILTIN_FIX_20261221.md](docs/WALLPAPER_BUILTIN_FIX_20261221.md) |
| 🟡 | Photo wallpapers | Setting a photo as wallpaper no longer crashes the editor and a preview renders after about 15–20 seconds; tapping Add still reports that the wallpaper cannot be saved (try again later), and a retry hits a spatial-scene model download failure. Applying a photo wallpaper remains unresolved |
| ✅ | Kernel and boot | XNU 12377 boots and reboots back to the loader; the normal-reboot `/dev` unmount fix passed on device; boot-defaults ported (minimal miro table contains only `ufs_native_auto_hibern8=2`) |
| 🟡 | Battery and thermal | Cool-down profile (`touch_poll_us=4000`, `fb_threads=2`) retained; CPU 90/82/95 C and GPU 90/85/95 C limits aligned, `cpufreq_mhz=2400` and the old GPU cap removed, and the full SCMI table is reachable at 3532/4320 MHz. Boot-load windows reached both maximum levels and thermal limiting; idle cooled to about 71/64/59 C. Charging can still reach about 46 C; 42/45 C battery throttling, GPU 1.1 GHz and high-temperature GPU throttling, and long-run power are not separately stress-tested yet. See [docs/K90_THERMAL_ALIGN_20261221.md](docs/K90_THERMAL_ALIGN_20261221.md) |
| ❌ | Not implemented / not verified | Cellular/5G, sensors, location, AirDrop, screen mirroring, CarPlay, etc. |

Details, log evidence, limitations and payload/kernel SHA-256 values: [docs/CURRENT_STATUS_20261220.md](docs/CURRENT_STATUS_20261220.md), [docs/CURRENT_STATUS_20261218.md](docs/CURRENT_STATUS_20261218.md) and [docs/CURRENT_STATUS_20261216.md](docs/CURRENT_STATUS_20261216.md).

## 3. Key hardware facts (read-only measurements)

- **SoC**: SM8750 (`sun` v2, `soc_id=0x26a`), model `xiaomi,miro` / REDMI K80 Pro
- **Panel**: `qcom,mdss_dsi_o11u_42_02_0b_dsc_cmd`, 1440x3200, cmd mode + DSC 1.2, 4 lanes, 30 bpp, default 120 Hz; reset GPIO 98, ESD GPIO 87, backlight `bl_ctrl_dcs` (max `0x3fff`)
- **Touch**: Focaltech FT3683G (`focaltech_ts`, `ac0000.qupv3_1_geni_se/a88000.spi/spi0.0`, 19 MHz); IRQ GPIO 162, reset GPIO 161; firmware `focaltech_ts_fw_miro.bin` (114,688 B)
- **Wi-Fi**: `17cb:110e` (`mhi_110e_00`), firmware directory `/vendor/firmware_mnt/image/peach/`, default BDF `bd_p81.elf`
- **Pins**: `wlan_en=GPIO16`, `sw_ctrl=GPIO18`, `wlan_sw_ctrl=GPIO19`, `clkreq=GPIO103`, `BT_EN=PM8550VE GPIO3` (same as K90)
- **PCIe RC0**: parf `0x1c00000`, phy `0x1c06000`, dm_core `0x40000000` (ELBI `+0xf20`, iATU `+0x1000`); BAR0 2 MiB
- **Framebuffer**: splash/GOP `0xfc800000`, size `0x2b00000` (same address and size as K90)

Sources and extraction commands: [docs/J123_FACTS.md](docs/J123_FACTS.md) and [docs/EXTRACT.md](docs/EXTRACT.md).

## 4. Repository layout

| Path | Contents |
|---|---|
| `docs/` | Porting plans, assessments, UEFI/kernel bring-up records, hardware evidence and session notes (`MIGRATION_PLAN.md`, `K90-MIGRATION-ASSESSMENT.md`, `UEFI_BRINGUP_L0.md`, `J123_FACTS.md`, `EXTRACT.md`, `SESSION_NOTES_*.md`) |
| `scripts/` | One-off analysis, patch, packaging and evidence-collection scripts (`.py`/`.sh`/`.ps1`/`.s`/`.c`, plus small `*.toml`/`*.json` configs) |
| `assets/` | `miro` board fact sources: DTS, panel/touch/display/Wi-Fi driver sources, MHI private headers and glue |
| `patches-local/` | Kernel source change snapshots and `.patch` files (`bsd_init`, `SourceStorage`, `OSKext`, `RamoopsLog`, `corecrypto`, etc.) |
| `board/` | Board components: `miroPkg/` (UEFI boot-progress colour driver), `mu/` (watchdog driver), `k90-boot/` (stage0 for miro), `unixnu/` (device/profile templates and skeleton scripts) |
| `ios26-23G90/` | 23G90 root-image policy tools and metadata |
| `patches-local/current-20261216/` | 2026-12-16 source snapshots: `xnu/files/{bsd/dev/annibale,bsd/dev/pk,bsd/dev/mhi,osfmk/arm64/loader_return.c,iokit/Kernel/MiniFramebufferYuv.inc}`, `xnu26/files` + patches, patched `bootargs.c`, build scripts and launchd/BlueTool configs |
| `docs/CURRENT_STATUS_20261220.md` | Persistent dual boot, offline APFS growth to 64 GiB, front-camera orientation fix and remaining camera limits |
| `docs/PREP_TORCH_BACKLIGHT_20261220.md`, `patches-local/current-20261220/torch-backlight/` | Offline torch/brightness preparation notes and K80 calibration patch sources (pending device verification) |
| `docs/PREP_K90OPT_20261220.md`, `patches-local/current-20261220/k90opt/` | Offline preparation notes and actual K80 change patch for six K90 v0.3.3 generic optimizations (pending device verification) |
| `docs/VALIDATION_20261221.md` | Candidate C on-device validation record: passes, untriggered threshold/pressure checks and wallpaper save failure evidence |
| `docs/K90_THERMAL_ALIGN_20261221.md`, `patches-local/current-20261221/k90full-thermal/` | K90 v0.3.3 full CPU/GPU thermal and 3532/4320 MHz ceiling alignment notes, boot validation and K80 kernel patch |
| `docs/WALLPAPER_BUILTIN_FIX_20261221.md`, `patches-local/current-20261221/wallpaper-fix/` | Root causes and device validation of the built-in wallpaper gallery fix, plus the K80 Metal texture-usage patch |
| `docs/CURRENT_STATUS_20261216.md` | Supported-feature table, key fixes, log evidence, limitations and baseline |
| `scripts/apfs_grow.py`, `scripts/make_boot_dual.py` | Offline APFS container grow patch generator and standalone boot image builder |
| `scripts/dualboot_ios_switch/`, `patches-local/current-20261220/` | KernelSU Android-to-iOS Action and K80 xnuloader persistent payload/slot detection sources |

> Historical scripts may retain local path placeholders from development records; new tools take CLI arguments and do not depend on local directories. Adjust paths to your environment before reuse.

## 5. Not included in this repository

The following are large, third-party proprietary or machine-specific and are excluded via [`.gitignore`](.gitignore):

- OS images, boot images and firmware: `*.img`, `*.bin`, `*.efi`, `*.fd`, `*.elf`, `*.macho`, `*.xnup`, `*.apfs`, `*.apk`, `*.ipa`, etc.
- Apple proprietary binaries and keys/policies/kernel caches/userland extracted from IPSW or a device
- Local reference repository clones, build trees, IPSW extractions, firmware module lists, frame captures and experiment logs
- Build/experiment logs: `*.log`, `*.dis`, `*.o`, `*.out`, `*.txt`

## 6. References and acknowledgements

- [iola1999/hackios-redmi-k90-annibale](https://github.com/iola1999/hackios-redmi-k90-annibale): K90 iOS 26 project and structural baseline for this port
- [oosexgang](https://github.com/oosexgang): HackiOS kernel (XNU port), loader, userland adaptation and graphics tooling
- [Project Silicium](https://github.com/Project-Silicium): Mu-Silicium UEFI

## 7. License

Original scripts, patches and documents in this repository are licensed under the MIT License; see [`LICENSE`](LICENSE). Files under `assets/` and other third-party material remain copyright of their respective authors and under their original licenses.

## 8. Disclaimer

- This is experimental work provided as-is, without express or implied warranty.
- Unlocking the bootloader, modifying partition tables or flashing third-party images is risky and may cause data loss, boot failure or warranty issues. Back up everything and assess the risk yourself.
- Authors and contributors are not liable for direct or indirect damages from use or misuse of this project and its scripts.
- This project is not affiliated with Apple Inc., Xiaomi/REDMI or Qualcomm. The repository does not include or distribute iOS system files or vendor firmware; obtain and use them legally under their respective licenses.

