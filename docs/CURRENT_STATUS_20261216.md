# 当前工作状态与已修复功能（2026-12-16）

本页记录 `miro`（REDMI K80 Pro，SM8750）在 2026-12-15 至 2026-12-16 期间完成并上机验证的修复。此前 README 中的「无法进入用户态」状态已过时：设备已能启动 iOS 26.6.2（23G90）到桌面并日常使用。

> 仓库按 `.gitignore` 不保存 payload、内核 macho、APFS root、IPA、固件等二进制。当前测试产物名称、SHA-256 和构建方式见本页；对应源码快照在 `patches-local/current-20261216/`。

## 1. 当前基线

| 项目 | 值 |
|---|---|
| 设备 | REDMI K80 Pro (`miro`) · iOS 26.6.2 23G90 · XNU 12377.121.6 |
| 测试 payload | `iter392bx-ftsmulti.bin`（52,982,664 B，sha256 `9d581d2baf511580d8011b494afc997e073c4789744d6b3428140885652267ca`） |
| 内核 | `kernel-ftsmulti.macho`（sha256 `0534F96E6283D05444E90CF13BBFF4BA788DBA4E3A4732DD57CEEBB447372BD2`） |
| Root | `root-p4-bt11.apfs`（含 `Applications/TrollStore.app`；sha256 `35d5b194…cb86c`） |
| 启动 tag | `pkm1bt4ai2`（2026-12-16 21:18 启动成功） |
| 回退 payload | `iter392bw-cool2.bin`（无多点触控，保留降温参数）、`iter392bu-ufsh8b.bin`（UFS Auto-Hibern8，无降温/多点） |

### 当前启动参数（payload cmdline，省略 xnuloader 自动前缀）

```text
debug=0x10e rootdev=md0 root_apfs=ufs_darwin ufs=2 ufs_native=1 launchd_unsecure_cache=1
cpus=6 bootcpu=7 small_cores_after=0 adreno8=23 adreno8_pause=0 adreno8_fine=0
adreno8_keep=1 adreno8_return=0 adreno8_speed=10 adreno8_floor=5 adreno8_secure_preflight=4
metal=1 cpufreq=1 gpu_coherent=1 dl_max=1 touch_poll_us=4000
pcie_power=1 pcie_sleep_clock=board pcie_smps_hpm=1 pcie_aop_pdc=1
wifi_mac=5c:40:71:64:52:e2 pcie_features=6 pcie_qdss=1 pcie_aux_uc=1 battery=1
fbwidth=1206 fbheight=2622 fbpitch=460 touchscreen=3 buttons=1 pcie=11 pcie_iova=1
audio_reach=1 nw_pk=1 nw_pdc=0 nw_pk_scan_early=1 fb_threads=2 fb_pri=92 fb_filter=0
fb_flip=2 fb_beat=0 fb_hz=120 fb_ca_hz=120 adreno8_ifpc=1 pcie_bt_en=1 bt=4 autounlock=1
cpufreq_mhz=2400 fts_debug=1
```

`annibale_boot_defaults.h` 中默认值为 `ufs_native_auto_hibern8=2`。

## 2. 已修复/可用功能总表

| 功能 | 状态 | 主要修复 | 源码/配置 |
|---|---|---|---|
| 启动到 iOS 用户态、桌面、Metal 显示 | ✅ | 板级早期 bring-up（此前已完成）以及后续显示/视频性能修复 | `xnu/files/bsd/dev/annibale/`、`iokit/Kernel/MiniFramebufferYuv.inc` |
| 视频播放 / B 站卡片流畅度、消闪 | ✅ | `pk76`：缓存行流式 YUV + 缓存上一帧/按行 memcpy；实测约 47–56 fps | `MiniFramebufferYuv.inc`（当前快照） |
| Wi‑Fi 2.4G + 5G | ✅ | 5G 低段 5 信道扫描；`peach_wmi_passive_scan_merged()` 先扫 5G 再扫 2.4G 并按 BSSID 合并；`wa->channels[]` 保留 5G 频率修复 `vdev_start`；扫描目标保留全部 BSS；Wi‑Fi 关闭再打开恢复扫描 | `xnu/files/bsd/dev/pk/`（`PeachWmi.c/.h`、`pk.c` 等） |
| 蓝牙固件/协议栈 | ✅ | 从 `ufs_bluetooth_a` FAT16 提取 Brahma `brhbtfw20.tlv`/`brhbtnv20.bin`；驱动由 HMT 改为 Brahma；2 ms pacing；NVM 最后一片 `cresp=6` 视为 end‑of‑NVM；HCI reset 成功；LE 扫描成功 | `annibale_bt_hci.c`、`annibale_bt_uart.c`、`annibale_bt_ios.c` |
| iOS bluetoothd / HCI | ✅ | 合并 `launchd.plist` 缓存（含 8 个蓝牙 job）、BlueTool 替身 `/annibale/bin/bluetool`、环境 `BT_CHIP=ACI BT` / `BT_HCI_TRANSPORT=H4:POSIX`；日志出现 `bt: connected to com.apple.uart.sk.bluetooth`，HCI 命令/LE advertising 正常 | `annibale_bt_ios.c`、root `xpc/launchd.plist`、`LaunchDaemons/com.apple.BlueTool.plist` |
| 蓝牙开关 → 重新扫描 | ✅ | bluetoothd 重开时清理/重置 HCI ring 与 H4 状态；重启后能再次扫描 | `annibale_bt_ios.c` 等（当前快照） |
| 蓝牙音频路由 | ✅（路由通，音质仍有已知限制） | 替换掉会拦截 `BTAudioHALPlugin` 的 audiomxd dylib，只保留 endpointmanager 注入；确认音频走 A2DP、`BluetoothA2DPOutput` 激活 | root prompt / dylib（非源码，说明见下） |
| TrollStore | ✅ | root 增加 `/annibale/Applications/TrollStore.app`；`trollstorehelper`/LaunchDaemon/`rc.jobs` 原本已有；清理旧容器后由 `register-system` 重新注入 MCM 容器（新容器 `0DC05AC0-…`）；已能 `open` 并列出 App | root `/Applications/TrollStore.app`、`/annibale/bin/trollstorehelper` |
| UFS Auto‑Hibern8 | ✅ | K90 v0.3.3 UFS 驱动 backport；miro 专属修复：`ufs_native_map(true)` 跳过 loader 多列的 512B 无 GPT `unit6`；`annibale_ufs_quiesce()` 改 bool，交还失败用 loader_jump reason 13 保留资源 | `annibale_ufs*.c/.inc`、`annibale_ufshc*.inc`、`osfmk/arm64/loader_return.c` |
| boot‑args 默认值表 | ✅ | 移植 K90 `PE_parse_boot_default()` 机制；新增 miro 专用的最小 `annibale_boot_defaults.h`（仅 `ufs_native_auto_hibern8=2`，未照搬 K90 的显示/GPU 默认值） | `pexpert/gen/bootargs.c`、`xnu26/files/pexpert/gen/annibale_boot_defaults.h` |
| 屏幕多点触控 | ✅ | 原驱动只算全局质心、finger 恒为 0；新驱动把 720 节点电容图做 8 连通分割（最多 10 指），逐指质心、最近邻追踪、稳定槽位、两帧确认/释放；实测日志出现 slot 0/1/2 独立事件 | `annibale_fts.c`（当前快照） |
| 降温 profile | ✅（效果受充电发热限制） | `touch_poll_us` 1000→4000、`fb_threads` 4→2、`cpufreq_mhz=2400`；保留 120Hz/GPU 设置；不作 PSCI C4/CL5 改动 | payload cmdline |

## 3. 本轮关键修复说明

### 3.1 Wi‑Fi 双频扫描与重开

- 固件不接受混合扫描列表（同时带高 5G 信道或 2.4+5G 时 5G RX=0），因此拆成两次扫描后合并。
- `pk87` 发现合并后 `vdev_start()` 在 `wa->channels[]` 里找不到 5200 MHz，因为第二遍 2.4G 扫描覆盖了信道表；`pk88` 在合并时把 5G 低段信道补回不重复。
- Wi‑Fi 手动重开时 `peach_wmi_passive_scan_target()` 按 SSID 过滤把 BSS 滤空，改为保留全部 BSS（仍走合并扫描）。
- 相关源码：`patches-local/current-20261216/xnu/files/bsd/dev/pk/PeachWmi.c/.h`、`pk.c`、`annibale_pk_platform.c`。

### 3.2 蓝牙（Brahma / bluetoothd / 开关）

- 从分区的 FAT16 提取 `brhbtfw20.tlv`、`brhbtnv20.bin` 等，驱动文件从 `hmt*` 改 `brh*`；UART TX deadline 延长，ramp 每片 2 ms pacing；NVM 最后一片 `cresp=6` 视为结束并继续；之后 HCI reset 与 LE scan 均成功。
- `launchd.plist` 精简缓存原本没有蓝牙 job：合并了 8 个蓝牙 LaunchDaemon，并替换 BlueTool；bluetoothd 环境设置 `BT_CHIP=ACI BT`、`BT_HCI_TRANSPORT=H4:POSIX`。
- 当前快照包含 `annibale_bt_hci.c`、`annibale_bt_uart.c`、`annibale_bt_ios.c`；root 配置见 `patches-local/current-20261216/root/`。
- 已知问题：A2DP 音频路由已通，但 UART 115200 带宽导致音质仍刺耳，尚未修复。

### 3.3 TrollStore

- 之前 root 里已有 `trollstorehelper`、`LaunchDaemons/com.annibale.trollstore.plist` 和 `etc/rc.jobs`，只缺 `/annibale/Applications/TrollStore.app`。
- 加入 K90 v0.3.3 的 `TrollStore.app` 并重建 root 后，启动时 `register-system` 因旧容器 `66A7BC19-…` 异常报 `Unable to unregister`；用 `/annibale/bin/trollstorehelper uninstall-trollstore preserve-apps` 清掉旧容器并重新注册，生成新容器 `0DC05AC0-CD18-4410-8703-C30BC9442557`。
- 验证：`trollstorehelper list` 包含 `com.opa334.TrollStore`，`trollstorehelper open com.opa334.TrollStore` 输出 `opened`。

### 3.4 UFS Auto‑Hibern8 与 boot‑defaults

- 从 K90 v0.3.3 移植 UFS 驱动，并在 `annibale_ufshc_intr.inc` 里删掉依赖 miro 不存在的 `gic_v3_spi_state()`/`gic_v3_spi_route_report()` 的诊断 sysctl；补齐 `annibale_ufshc_rpmb.inc`、`annibale_ufshc_uic.inc`。
- **miro 专属根因**：旧内核的 `ufs_native=1` 也一直退回 loader；因为 loader 额外列了 `unit6`（`block_size=512`、无 GPT），`ufs_native_map(true)` 把整个地图判失败。修复为 `all_units` 时跳过 `block_size != 4096` 的单元，其余照常校验。
- `loader_return.c`：`annibale_ufs_quiesce()` 返回 bool；`ufs_quiesced = cpus_stopped && annibale_ufs_quiesce()`；失败时 `loader_jump` reason **13** 保留资源。
- 验证日志：`ufs: native: link probe 5 auto_hibern8 2` → `Auto-Hibern8 runtime: enabled=1` → `bandwidth given back after 50 ms idle: ok`；随后重启回到 loader fastboot 并再次启动仍 `enabled=1`。

### 3.5 多点触控

- 原 `annibale_fts.c` 从 720 节点电容图求一个全局质心，所有手指被合成一个点且 `finger` 固定 0。
- 新实现：`delta <= -FTS_DELTA/2` 的节点做 8 连通组件；组件按总权重排序；每组件按与原单指一致的节点数/权重门槛过滤、计算加权质心与坐标缩放；已按下手指最近邻匹配、候选两帧确认、丢失两帧释放；每指独立 `DOWN/MOVE/UP` 与 `finger` 0..9。
- 实测日志出现 `fts: slot 0 down …`、`slot 1 …`、`slot 2 …`，用户确认双指缩放/三指可用。
- 限制：仍是电容图峰分割，极近/重叠手指可能合并为一个组件；目前 `fts_debug=1` 只记录 down/up。

### 3.6 降温 profile

- `iter392bw-cool2.bin` 起：`touch_poll_us=4000`、`fb_threads=2`、`cpufreq_mhz=2400`；120 Hz、GPU 频率策略保持。
- 实测待机 30 s 的 cpufreq 由原来 domain0/1 大量 3072 MHz 降到约 1017–1555 MHz，传感器约 58–61 °C（最热 70.6 °C→70.3 °C）。
- **注意**：测试时电池约 46 °C、USB 充电电流 0.6–1.0 A，电池温度仍由充电主导。要显著降温需先拔掉充电线/锁屏复测。未测长时锁屏功耗与读延迟。

## 4. 源码快照：`patches-local/current-20261216/`

该目录是 2026-12-16 的当前 miro 来源快照（过滤掉了 `.bak*`、`BUILD/` 与 21 MB 的 `caldb_inc.h` 生成表）：

- `xnu/files/bsd/dev/annibale/` — 触摸、UFS、蓝牙、音频、电池、电源、CPU 变频等板级驱动；
- `xnu/files/bsd/dev/pk/` — Wi‑Fi `peach` 驱动；`xnu/files/bsd/dev/mhi/` — PCIe/MHI；
- `xnu/files/iokit/Kernel/MiniFramebufferYuv.inc` — 显示/视频修复；
- `xnu/files/osfmk/arm64/loader_return.c` — UFS 交还保护；
- `xnu/files/bsd/sys/annibale_input.h` — 输入 ABI；
- `xnu26/files/`、`xnu26/patches/` — xnu26 补丁与覆盖文件（含 `annibale_boot_defaults.h`）；
- `xnu-src/xnu-12377.121.6/pexpert/gen/bootargs.c` — 已打 boot-defaults 补丁的源文件；
- `scripts/` — 本次使用的 payload 构建与启动重试脚本（含 `boot_wifi_nopoll.py`）；
- `root/` — BlueTool plist 与 launchd 合并配置。

## 5. 复现/构建提示（本机路径仅作过程记录）

- 内核在 macOS 构建机（WSM）的 `~/hackios-xnu-kernel`，`xnu26/build-macos.sh` 会把 `xnu/files` 与 `xnu26/files` 覆盖进 `xnu-src`；`xnu26/patches` 只在首次 `xnu26/apply.sh` 应用。
- payload 由 `scripts/build_iter392bx_ftsmulti.py` 一类的脚本基于上一版 payload 替换 kernel/root/cmdline 生成；实际二进制不提交。
- 启动每次可能出现蓝牙 ramp stall（`bt: stop:`）；重试脚本会自动重来。
- 已知未解决：A2DP 音质（115200 带宽）、充电时的电池高温、长时功耗/延迟数据、极近双指合并。
