# REDMI K80 Pro (`miro`) 运行 iOS 26 · 板级移植与 bring-up 工作区

> 基于 [iola1999/hackios-redmi-k90-annibale](https://github.com/iola1999/hackios-redmi-k90-annibale) 的 K90（`annibale`）iOS 26 技术栈，把 **REDMI K80 Pro（SM8750，代号 `miro`）** 的板级差异补进去：UEFI、面板、触摸、Wi‑Fi/PCIe、存储与根文件系统。

> **状态：实验阶段 / 开发中。** 本仓库只是 bring-up 过程中的**源码、补丁、文档与诊断脚本**存档，不包含任何可刷写的系统镜像、iOS 系统文件或手机厂商固件，也**没有可用的发行包**。设备目前无法正常进入 iOS 用户态。

## 1. 目标与思路

K90（`annibale`）与 K80 Pro（`miro`）同为 SM8750 平台，Wi‑Fi 同为 WCN7850 家族，因此复用 K90 已验证的：

- SM8750 平台层（GICv3+ITS、arch timer、PSCI/SMP、UFS、APFS/NVRAM/panic 落盘）
- Adreno 830 图形栈（Mesa/ir3 + AnnibaleMetal）
- 原生 ath12k + LinuxKPI 的 Wi‑Fi 架构
- 工具链（IPSW/AEA、mkbootimg、mkapfs、IPSW profile、预链接内核打包）

需要为 `miro` 单独完成的部分：

| 模块 | 与 K90 的差异 | 现状 |
|---|---|---|
| UEFI PlatformPkg | 板级内存映射、FD 基址、面板/显示驱动 | 🟡 可构建并被 LK 接受，早期引导仍在排查 |
| 面板 | Novatek DDIC，1440×3200 @120 Hz，cmd mode + DSC | 🟡 时序与初始化序列已提取，UEFI 面板 XML 已生成 |
| 触摸 | Focaltech FT3683G，SPI 19 MHz（K90 为 Goodix） | 🟡 总线/引脚/电源与固件已只读取证，驱动未移植 |
| Wi‑Fi / PCIe | `peach`（`bd_p81.elf`），K90 为 `kiwi`（`bd_p11.elf`）；引脚与 PCIe RC0 布局一致 | 🟡 PCIe/MHI 上电顺序与 BAR 窗口已整理，ath12k 复用进行中 |
| 存储 / 根文件系统 | 原厂方案走 Apple IOStorageFamily/APFS kext；备选 K90 的内置 APFS+UFS 栈 | 🟡 两条路线均在调试，未挂载成功 |
| 内核 | XNU 12377（arm64），设备补丁随版本漂移 | 🟡 可启动到 `bsd_init` / panic 文本屏阶段 |
| 用户态 | — | ❌ 未进入 |

## 2. 关键硬件事实（只读实测）

- **SoC**：SM8750（`sun` v2，`soc_id=0x26a`），机型 `xiaomi,miro` / `REDMI K80 Pro`
- **面板**：`qcom,mdss_dsi_o11u_42_02_0b_dsc_cmd`，1440×3200，cmd mode + DSC 1.2，4 lane，30 bpp，默认 120 Hz；reset GPIO 98，ESD GPIO 87，亮度 `bl_ctrl_dcs`（max `0x3fff`）
- **触摸**：Focaltech FT3683G（`focaltech_ts`，`ac0000.qupv3_1_geni_se/a88000.spi/spi0.0`，19 MHz）；IRQ GPIO 162，reset GPIO 161；固件 `focaltech_ts_fw_miro.bin`（114,688 B）
- **Wi‑Fi**：`17cb:110e`（`mhi_110e_00`），固件目录 `/vendor/firmware_mnt/image/peach/`，默认 BDF `bd_p81.elf`
- **引脚**：`wlan_en=GPIO16`、`sw_ctrl=GPIO18`、`wlan_sw_ctrl=GPIO19`、`clkreq=GPIO103`、`BT_EN=PM8550VE GPIO3`（与 K90 一致）
- **PCIe RC0**：parf `0x1c00000`、phy `0x1c06000`、dm_core `0x40000000`（ELBI `+0xf20`，iATU `+0x1000`）；BAR0 2 MiB
- **帧缓冲**：splash / GOP `0xfc800000`，大小 `0x2b00000`（与 K90 同址同大小）

详细来源与提取命令见 [`J123_FACTS.md`](J123_FACTS.md) 与 [`EXTRACT.md`](EXTRACT.md)。

## 3. 仓库结构

| 路径 | 内容 |
|---|---|
| `MIGRATION_PLAN.md` | 迁移总计划：板级事实提取、Wi‑Fi 栈复用、分阶段路线 |
| `K90-MIGRATION-ASSESSMENT.md` | 转向 K90 方案的可行性与 Phase A–D 评估 |
| `UEFI_BRINGUP_L0.md` | UEFI 亮屏记录：镜像解剖、进度色驱动与真机判读 |
| `J123_FACTS.md` / `EXTRACT.md` | J1/J2/J3 只读判定结果；资产提取手册 |
| `SESSION_NOTES_*.md` | 2026-12-03 / 12-04 各阶段实验记录与根因分析 |
| `assets/` | `miro` 板级事实源文件副本：DTS、Panic 面板/触摸/显示/Wi‑Fi 驱动源码、MHI 私有头与 glue |
| `patches-local/` | 内核源码改动快照与 `.patch`（`bsd_init`、`SourceStorage`、`OSKext`、`RamoopsLog`、`corecrypto` 等） |
| `miroPkg/` | UEFI 进度色诊断驱动 `MiroProgressDxe`（GOP 就绪红 / ReadyToBoot 绿 / ExitBootServices 蓝） |
| `mu/` | `MiroWdtTest` UEFI 看门狗测试驱动 |
| `k90-boot/` | `miro` 版 stage0（arm64 汇编，无 libc）及其构建脚本 |
| `unixnu/` | UniXNU 设备/profile 模板与骨架生成脚本 |
| `ios26-23G90/` | 23G90 根镜像策略工具（`make-policies.py`、`scan_23g90.py`、`swap-23G90.sh`、`99-restore-23F84.sh`、元数据） |
| `*.py`（顶层） | bring-up 期间的一次性分析、打补丁、打包与取证脚本 |

> 顶层脚本中保留了大量开发机绝对路径（如 `G:\ios26\...`、`/home/...`），仅作过程留档；复用前请按本机环境修改。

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
