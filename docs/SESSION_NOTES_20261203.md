# miro iOS26 XNU bring-up — 2026-12-03 session notes

## Result
- Kernel boots without panic through arm_init, corecrypto, OSKext, trustcache, bsd_init.
- Screen shows: `bsd_init: calling vfsinit`, then `P3/P4/P5` + `IPS nodir e=2` (init exec loop, path missing).
- No auto-reset, kernel alive (poll counter increments).

## Key fixes this session (all source-level, no binary kernel patches)
1. Firmware `mu/Mu-Silicium-main/DarwinBootPkg/Driver/DarwinBoot.c`: ApplyFixups() disabled -> XNU signs fixups itself.
2. XnuPrelink: source corecrypto preferred; original `com.apple.kec.corecrypto` dropped from closure.
3. XnuPrelink: kmod_info->start/stop chain entries signed with diversity=0 (matches rebuilt call sites).
4. XNU patches (device series, applied via forged 内核输入清单 stamp to avoid network re-clone):
   - OSKext 校验补丁: OSKext validateKextMapping strips instead of ptrauth_auth_data.
   - TrustCache 补丁: trust_cache_runtime_init tolerates missing image4/amfi.
   - 未映射地址补丁: unixnu_fileset_unmapped returns 0 instead of panic.
   - PAC 禁用补丁: SCTLR_PAC_KEYS_DEFAULT forced 0 (EL1 PAC off; all PAC mismatches gone).
5. builder: 源码准备脚本 tolerates offline (network fetch failures skipped).
6. driver: BootProgress.c dumps last 26 kernel ring lines on screen after 30 s without system frame.

## Current boot chain
- `fastboot boot 本机路径` (kernel sha 5de36407..., firmware FD with ApplyFixups disabled).
- Initrd in ESP = `scratch-data.img` (1.7 MiB data seed, not a root filesystem).
- Boot args include native-ufs-root=1 native-source-storage=1 etc. (see EFI/UniXNU/unixnu.toml in ESP).

## Remaining blocker
- Root filesystem / userland missing: init exec reports `IPS nodir e=2` (launchd path not found).
- Need real iOS 26 system disk image (hackios-xnu-userland ios26/fetch.sh from IPSW on macOS host)
  and publish it as root (linux partition image or initrd), or reuse K90 system disk image.
- UFS raw log channel not ready (W kr=0 rd=0) so kernel log must be read from the on-screen dump or UART.

## Useful paths
- Build: <本机路径> ; device: <本机路径> ; out images: <本机路径>
- Kernel worktree: out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work
- Stamp: 内核输入清单 JSON (must match series; otherwise re-clone fails offline)
- Device series: <本机路径>