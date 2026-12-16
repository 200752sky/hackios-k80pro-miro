# REDMI K80 Pro (`miro`) 运行 iOS 26 · 板级移植与 bring-up 工作区

> 基于 [iola1999/hackios-redmi-k90-annibale](https://github.com/iola1999/hackios-redmi-k90-annibale) 的 K90（`annibale`）iOS 26 技术栈，把 **REDMI K80 Pro（SM8750，代号 `miro`）** 的板级差异补进去：UEFI、面板、触摸、Wi‑Fi/PCIe、存储与根文件系统。

> **状态：已进入 iOS 26 用户态并可日常使用（2026-12-16）。** 当前测试 payload 为 `iter392bx-ftsmulti.bin`：可启动 iOS 26.6.2（23G90）到桌面，Wi‑Fi 2.4G+5G、蓝牙（iOS bluetoothd/HCI）、TrollStore、多点触控、UFS Auto‑Hibern8 与降温 profile 均已上机验证。完整修复记录见 [docs/CURRENT_STATUS_20261216.md](docs/CURRENT_STATUS_20261216.md)。本仓库仍是源码/补丁/文档存档，**不包含可刷写的系统镜像、iOS 系统文件或手机厂商固件**。

## 1. 目标与思路

K90（`annibale`）与 K80 Pro（`miro`）同为 SM8750 平台，Wi‑Fi 同为 WCN7850 家族，因此复用 K90 已验证的：

- SM8750 平台层（GICv3+ITS、arch timer、PSCI/SMP、UFS、APFS/NVRAM/panic 落盘）
- Adreno 830 图形栈（Mesa/ir3 + AnnibaleMetal）
- 原生 ath12k + LinuxKPI 的 Wi‑Fi 架构
- 工具链（IPSW/AEA、mkbootimg、mkapfs、IPSW profile、预链接内核打包）

需要为 `miro` 单独完成的部分：

| 模块 | 与 K90 的差异 | 现状 |
|---|---|---|
| 启动到 iOS 用户态 | — | ✅ 已能启动到 iOS 26.6.2 (23G90) 桌面并日常使用；当前测试 payload 见状态记录 |
| 面板 / 显示 / GPU | Novatek DDIC，1440×3200 @120 Hz，cmd mode + DSC | ✅ 面板、Metal、视频硬解可用；B 站缓存行流式 YUV + 消闪（pk76） |
| 触摸 | Focaltech FT3683G（SPI / 手工位操作） | ✅ 单指与多指；720 节点电容图 8 连通分割，独立 finger slot 0..2 实测 |
| Wi‑Fi / PCIe | `peach`（`bd_p81.elf`），K90 为 `kiwi` | ✅ 2.4G+5G 双扫描合并、5G 自动连接、Wi‑Fi 重开恢复扫描 |
| 蓝牙 | Brahma `brhbtfw20.tlv` / `brhbtnv20.bin` | ✅ Brahma 固件下载、bluetoothd/HCI/LE 打通；A2DP 路由通，音质仍受 115200 带宽限制 |
| 存储 / 根文件系统 | 走 miro 的 UFS/APFS + loader 交还 | ✅ APFS root 可启动；UFS native + Auto‑Hibern8 已启用（loader_return reason 13 保护） |
| 内核 | XNU 12377（arm64），补丁随版本漂移 | ✅ boot-defaults、UFS backport、多点触控、降温 profile 均已并入当前测试内核 |
| 用户态 | — | ✅ 桌面、多个 App（含汽水音乐/Audion/TrollStore 安装 App）、音视频 |

### 2026-12-16 已修复功能（摘要）

- **Wi‑Fi**：2.4G + 5G 双扫描合并、`vdev_start` 5G 信道表修复、扫描目标保留全部 BSS、Wi‑Fi 关闭再打开恢复扫描。
- **蓝牙**：Brahma 固件（`brhbtfw20.tlv`/`brhbtnv20.bin`）适配、2 ms pacing、NVM `cresp=6` 容错、HCI reset、LE scan、launchd 缓存合并、BlueTool 替身、iOS bluetoothd 通道与 HCI 流量；修复重开扫描；A2DP 路由修复（路由通，音质仍有已知限制）。
- **TrollStore**：root 增加 `/annibale/Applications/TrollStore.app`，清理旧容器后重新注册并成功打开。
- **UFS Auto‑Hibern8 与 boot‑defaults**：移植 K90 v0.3.3 UFS 驱动；修复 miro 的 `unit6`（512B 无 GPT）导致 `ufs_native_map()` 全部回退 loader 的问题；`annibale_ufs_quiesce()` 改 bool 并在失败时保留资源；默认值表只放 `ufs_native_auto_hibern8=2`。
- **屏幕多点触控**：`annibale_fts.c` 从单质心改为 8 连通多峰分割 + 逐指槽位追踪；日志已见 slot 0/1/2。
- **降温 profile**：`touch_poll_us=4000`、`fb_threads=2`、`cpufreq_mhz=2400`，保留 120 Hz 与 GPU 策略；实测待机 CPU 频率显著下降。

详情、日志证据、限制和当前 payload/kernel SHA 见 [docs/CURRENT_STATUS_20261216.md](docs/CURRENT_STATUS_20261216.md)。

## 2. 关键硬件事实（只读实测）

- **SoC**：SM8750（`sun` v2，`soc_id=0x26a`），机型 `xiaomi,miro` / `REDMI K80 Pro`
- **面板**：`qcom,mdss_dsi_o11u_42_02_0b_dsc_cmd`，1440×3200，cmd mode + DSC 1.2，4 lane，30 bpp，默认 120 Hz；reset GPIO 98，ESD GPIO 87，亮度 `bl_ctrl_dcs`（max `0x3fff`）
- **触摸**：Focaltech FT3683G（`focaltech_ts`，`ac0000.qupv3_1_geni_se/a88000.spi/spi0.0`，19 MHz）；IRQ GPIO 162，reset GPIO 161；固件 `focaltech_ts_fw_miro.bin`（114,688 B）
- **Wi‑Fi**：`17cb:110e`（`mhi_110e_00`），固件目录 `/vendor/firmware_mnt/image/peach/`，默认 BDF `bd_p81.elf`
- **引脚**：`wlan_en=GPIO16`、`sw_ctrl=GPIO18`、`wlan_sw_ctrl=GPIO19`、`clkreq=GPIO103`、`BT_EN=PM8550VE GPIO3`（与 K90 一致）
- **PCIe RC0**：parf `0x1c00000`、phy `0x1c06000`、dm_core `0x40000000`（ELBI `+0xf20`，iATU `+0x1000`）；BAR0 2 MiB
- **帧缓冲**：splash / GOP `0xfc800000`，大小 `0x2b00000`（与 K90 同址同大小）

详细来源与提取命令见 [`docs/J123_FACTS.md`](docs/J123_FACTS.md) 与 [`docs/EXTRACT.md`](docs/EXTRACT.md)。

## 3. 仓库结构

| 路径 | 内容 |
|---|---|
| `docs/` | 迁移计划、评估、UEFI/内核 bring-up 记录、硬件取证与各阶段实验笔记（`MIGRATION_PLAN.md`、`K90-MIGRATION-ASSESSMENT.md`、`UEFI_BRINGUP_L0.md`、`J123_FACTS.md`、`EXTRACT.md`、`SESSION_NOTES_*.md`） |
| `scripts/` | bring-up 期间的一次性分析、打补丁、打包与取证脚本（`.py`/`.sh`/`.ps1`/`.s`/`.c` 及少量配置 `*.toml`、`*.json`） |
| `assets/` | `miro` 板级事实源文件副本：DTS、面板/触摸/显示/Wi‑Fi 驱动源码、MHI 私有头与 glue |
| `patches-local/` | 内核源码改动快照与 `.patch`（`bsd_init`、`SourceStorage`、`OSKext`、`RamoopsLog`、`corecrypto` 等） |
| `board/` | 板级组件源码：`miroPkg/`（UEFI 进度色驱动 `MiroProgressDxe`）、`mu/`（`MiroWdtTest` 看门狗驱动）、`k90-boot/`（`miro` 版 stage0）、`unixnu/`（UniXNU 设备/profile 模板与骨架脚本） |
| `ios26-23G90/` | 23G90 根镜像策略工具（`make-policies.py`、`scan_23g90.py`、`swap-23G90.sh`、`99-restore-23F84.sh`、元数据） |
| `patches-local/current-20261216/` | 2026-12-16 当前源码快照：`xnu/files/{bsd/dev/annibale,bsd/dev/pk,bsd/dev/mhi,osfmk/arm64/loader_return.c,iokit/Kernel/MiniFramebufferYuv.inc}`、`xnu26/files` + `patches`、已打补丁的 `bootargs.c`、本次构建脚本与 BlueTool/launchd 配置 |
| `docs/CURRENT_STATUS_20261216.md` | 已修复功能总表、关键修复、日志证据、限制与当前基线 |

> 脚本中保留了大量开发机绝对路径（如 `G:\ios26\...`、`/home/...`），仅作过程留档；复用前请按本机环境修改。

## 4. 未纳入仓库的内容

以下内容体积大、属于第三方专有材料或仅与本机相关，已通过 [`.gitignore`](.gitignore) 排除，不在仓库与任何分发物中：

- 系统镜像、引导镜像与固件：`*.img`、`*.bin`、`*.efi`、`*.fd`、`*.elf`、`*.macho`、`*.xnup`、`*.apfs`、`*.apk`、`*.ipa` 等
- Apple 专有二进制及从 IPSW / 本机提取的产物（`ios26-23G90/keys/`、`policy-*/`、内核缓存、Userland 等）
- `work/`（参考仓库克隆、构建树、IPSW 解包）、`boot26_fd_modules/`、`boot26_esp/`、`vr/`、`autolog/`、`vidframes*/`
- 构建与实验日志：`*.log`、`*.dis`、`*.o`、`*.out`、`*.txt`

## 5. 参考与致谢

- [iola1999/hackios-redmi-k90-annibale](https://github.com/iola1999/hackios-redmi-k90-annibale)：K90 的 iOS 26 发行工程，本项目的基线与结构参照
- [oosexgang](https://github.com/oosexgang)：HackiOS 内核（XNU 移植）、loader、用户态适配与图形工具
- [Project Silicium](https://github.com/Project-Silicium)：Mu‑Silicium UEFI

## 6. 许可

本仓库的原创脚本、补丁与文档采用 MIT 许可证，见 [`LICENSE`](LICENSE)；`assets/` 等源自第三方项目的文件版权归各自作者所有，沿用原项目许可。

## 7. 免责声明

- 本项目处于实验阶段，按现状提供，不附带任何明示或默示的担保。
- 解锁 bootloader、修改分区表或刷入第三方镜像存在风险，可能导致数据丢失、设备无法启动或影响保修；操作前请自行完整备份并评估风险。
- 作者与贡献者不对因使用或误用本项目及其脚本而产生的任何直接或间接损失承担责任。
- 本项目与 Apple Inc.、Xiaomi / REDMI、Qualcomm 均无关联；仓库不包含也不分发任何 iOS 系统文件与厂商固件，相关文件须由使用者自行合法获取并遵守对应许可协议。
