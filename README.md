# REDMI K80 Pro (`miro`) 运行 iOS 26 · 板级移植与 bring-up 工作区

> 基于 [iola1999/hackios-redmi-k90-annibale](https://github.com/iola1999/hackios-redmi-k90-annibale) 的 K90（`annibale`）iOS 26 技术栈，把 **REDMI K80 Pro（SM8750，代号 `miro`）** 的板级差异补进去：UEFI、面板、触摸、Wi‑Fi/PCIe、存储与根文件系统。

> **状态：已进入 iOS 26 用户态，并完成持久化双系统启动与 APFS 扩容（2026-12-20）。** `boot_b` 内置 `xnuloader dual02` + 独立 XNUP 载荷，开机无需电脑即可在 iOS / Android / Fastboot 菜单切换；Android 侧可用 KernelSU 模块一键切回 iOS。iOS 数据容器已扩到 47.97 GiB（iOS 显示总空间 **64 GiB / 可用约 36 GiB**），Android userdata 保留 168 GiB；独立 APFS 数据卷 `darwin_var` 与 `darwin_nvram` 跨重启保留。相机：后摄拍照可用、前摄预览/成片方向已修，前摄颜色发灰偏绿与拍摄延迟仍未解决。完整记录见 [docs/CURRENT_STATUS_20261220.md](docs/CURRENT_STATUS_20261220.md) 与 [2026-12-18](docs/CURRENT_STATUS_20261218.md)（以及 [2026-12-16](docs/CURRENT_STATUS_20261216.md)、[2026-12-17](docs/CURRENT_STATUS_20261217.md)）。本仓库仍是源码/补丁/文档存档，**不包含可刷写的系统镜像、iOS 系统文件或手机厂商固件**。
>
> [English README](README.en.md) / 英文版 README

## 快速适配提示词（复制给 AI 编程助手）

> 想把这套经验快速迁到另一台机器，或让 AI 助手按本仓库流程带你复现时，直接复制下面的提示词并补全开头的 `<...>`。若目标就是复现 K80 Pro，可将设备填为 `REDMI K80 Pro (miro / SM8750)`。

```text
你是一名资深 ARM64 板级 bring-up / iOS 内核移植工程师。目标设备信息如下：
- 机型/代号：<device codename>
- SoC/平台：<SoC model, platform family>
- 引导与存储：<bootloader, A/B or A-only, boot header version, UFS LUN/GPT, partition layout>
- 外设：<panel, touch, Wi-Fi/BT, other>
- 我已有的合法材料：<IPSW/system image, firmware dump, dumps, logs, host build environment>
- 我希望达到的最小目标：<例如：UEFI 日志 / 内核启动 / 到桌面 / Wi-Fi / 双系统>

工作区是本仓库（REDMI K80 Pro `miro` 移植记录，基于 K90 `annibale`）。不要假设我的设备与 K80 相同；未知信息一律标记为未知。
先阅读：README.md、docs/CURRENT_STATUS_20261220.md、docs/J123_FACTS.md、docs/K90-MIGRATION-ASSESSMENT.md、docs/MIGRATION_PLAN.md、docs/UEFI_BRINGUP_L0.md 与 patches-local/ 下最新快照，再按下面的规则工作。

硬性规则：
1. 证据优先：每个结论区分“已验证 / 推断 / 未知”，引用日志、文件、地址或命令输出；不要猜寄存器值、引脚或分区。
2. 只做最小单变量改动；每步给出回滚；写分区、GPT、UFS 或刷机前先只读备份并校验字节数；不泄露密钥、固件或个人信息。
3. 仓库只做源码、补丁和文档存档：不要提交系统镜像、厂商固件、Apple 二进制、密钥、绝对本机路径或本地项目文件名；公开文档使用通用占位名与相对路径。
4. 不确定的破坏性操作先停下来列风险与替代方案；不要凭经验直接改 bootloader、NVRAM、GPT 或分区表。

请按里程碑推进；每完成一个里程碑给出：改动文件、验证方法、实际证据、未解决项、回滚方式：
M0 硬件画像：只读盘点 SoC、面板、触摸、Wi‑Fi/BT、存储、GPT、boot header，输出与 K80 的差异表。
M1 启动链：BootShim → UEFI FD → loader/fastboot → DTB/panel/framebuffer；先证明能显示并读出日志。
M2 内核：CPU/SMP/PSCI/GIC、timer、watchdog、UART/log ring、framebuffer、触摸；补 loader_return/返回契约与异常保护。
M3 存储：UFS native/Auto‑Hibern8、APFS 挂载、`darwin`/`darwin_var`/`darwin_nvram`、数据持久化与崩溃日志；验证重启后数据、设置与 NVRAM 保留。
M4 用户态与功能：launchd/注入、Metal/GPU、Wi‑Fi/BT/音频等，按最大阻塞排序逐项闭环。
M5 双系统与容量：独立 boot 槽的 loader 菜单（iOS/Android/Fastboot）、Android→iOS 切换入口、离线 APFS 容器扩容（参考 `scripts/apfs_grow.py`）、在线缩容与搬移前的完整备份和校验。
M6 收尾：更新现状文档与支持表，清理本机路径/本地文件名，给出复现步骤、已知限制与未验证项。

第一轮只输出：你对仓库和材料的理解、缺失信息清单、风险清单和 M0 计划，不要先改代码。之后每个里程碑都要用日志或哈希证明结果，不要用“应该可以”代替实测。
```

## 1. 目标与思路

K90（`annibale`）与 K80 Pro（`miro`）同为 SM8750 平台，Wi‑Fi 同为 WCN7850 家族，因此复用 K90 已验证的：

- SM8750 平台层（GICv3+ITS、arch timer、PSCI/SMP、UFS、APFS/NVRAM/panic 落盘）
- Adreno 830 图形栈（Mesa/ir3 + AnnibaleMetal）
- 原生 ath12k + LinuxKPI 的 Wi‑Fi 架构
- 工具链（IPSW/AEA、mkbootimg、mkapfs、IPSW profile、预链接内核打包）

## 2. 支持状态

✅ 支持　　🟡 部分支持　　❌ 暂不支持 / 不列入目标

| 状态 | 功能 | 说明 |
|---|---|---|
| ✅ | 系统与基础界面 | 已启动 iOS 26.6.2（23G90）到锁屏/桌面；设置与已安装 App 可进入使用 |
| ✅ | 应用安装（TrollStore） | 预装 TrollStore，可打开并直接安装解密后的 `.ipa` / `.tipa`；已装汽水音乐、Audion 等 |
| ✅ | Wi‑Fi | 2.4G + 5G 双扫描合并、5G 自动连接、重启自动重连、Wi‑Fi 关闭再打开恢复扫描 |
| 🟡 | 蓝牙与音频 | Brahma 固件下载、iOS bluetoothd/HCI、LE 扫描、开关重连可用；A2DP 路由已通，但 **115200 UART 带宽**导致音质仍刺耳（未解决） |
| ✅ | 扬声器与音量 | 双扬声器外放、音量调节已实测好用（用户确认）；内置麦克风录音与触觉反馈尚未单独验收；蓝牙 A2DP 限制见上行 |
| ✅ | 触摸与按键 | Focaltech FT3683G 多点触控可用（单指 / 双指 / 三指，slot 0–2 已实测）；按键与自动解锁沿用已有支持 |
| 🟡 | 图形与显示 | 1440×3200 @120 Hz 硬件渲染、Metal、视频硬解可用；B 站缓存行流式 + 消闪约 47–56 fps；未做全量 3D 性能验收 |
| ✅ | 存储与 UFS | APFS root 可启动；UFS native（LUN 0–5）与 **Auto‑Hibern8** 已启用；loader 交还保护已补 `loader_return` reason 13；独立 `darwin_var` APFS 数据卷 + `darwin_nvram` 持久化；iOS 总空间已扩到 64 GiB |
| ✅ | 双系统与启动菜单 | `boot_b` 持久化 `xnuloader dual02`（内置内核+ramdisk+rdimage），冷启动菜单可选 iOS / Android / Fastboot，无需电脑；Android 侧 KernelSU 模块一键切回 iOS；`userdata` 168G 与 Android 数据保留 |
| 🟡 | 相机 | 后摄 Camera.app 原生 UI 与拍照可用；前摄预览/成片方向已修；前摄调色发灰偏绿、拍摄延迟与 Video 模式重载未解决 |
| ✅ | 手电筒与亮度调节 | 候选 C 真机验收通过：控制中心手电按钮出现，AVFlashlight/内核 `/dev/annibale-torch` 点亮 500/1000 并可关闭；亮度范围 15–5460（最低/最高面板回读一致），重启后保留亮度（2248）。见 [docs/VALIDATION_20261221.md](docs/VALIDATION_20261221.md) |
| ✅ | 系统自带壁纸 | fix8 已通过真机与 8 分钟动态壁纸压力观察：恢复 `duetexpertd`/`mobileassetd`（后者仅开机一次）并仅对 IOSurface 导入渲染目标补 ShaderRead，画廊全部缩略图与 iOS 26 动态壁纸编辑器正常，无 GPU 耗尽/SpringBoard 崩溃循环。每次开机仍有一条 `mobileassetd` 安全个性化后台报告。见 [docs/WALLPAPER_BUILTIN_FIX_20261221.md](docs/WALLPAPER_BUILTIN_FIX_20261221.md) |
| 🟡 | K90 v0.3.3 通用优化 | 候选 C 真机验证（[VALIDATION_20261221.md](docs/VALIDATION_20261221.md)）：EDR 配置生效、PiliPlus/GLES 播放通过、普通重启通过；电池 42/45 °C 未达阈值未实测、Wi-Fi 扫描压力未复现；照片墙纸编辑器可渲染但「添加」保存失败（待排查） |
| ✅ | 内核与启动 | XNU 12377 可启动并正常重启回到 loader；boot‑defaults 机制已移植（miro 最小表仅 `ufs_native_auto_hibern8=2`） |
| 🟡 | 电池与温控 | 降温 profile（`touch_poll_us=4000`、`fb_threads=2`、`cpufreq_mhz=2400`）降低待机 CPU 峰值；**充电时电池仍可到约 46 °C**；电池温度护栏、长时功耗/延迟未测 |
| ✅ | K90 完整温控与满频对齐 | 内核 CPU 90/82/95 °C、GPU 90/85/95 °C 与 K90 v0.3.3 对齐；去掉 `cpufreq_mhz=2400`/旧 GPU 上限，SCMI 满表 3532/4320 MHz 实际可达，启动后压力窗口观测到两档满频与温度限档；空闲回落至约71/64/59 °C。GPU 最高1.1 GHz与高温触发尚未单独压测。见 [docs/K90_THERMAL_ALIGN_20261221.md](docs/K90_THERMAL_ALIGN_20261221.md) |
| ❌ | 暂未实现 / 未验证 | 蜂窝网络/5G、传感器、定位、隔空投送、屏幕镜像、CarPlay 等当前 miro 版本未做 |

<!-- 版式参照支持状态截图；状态按 miro 实际验证结果填写，未照抄其他项目的能力。 -->

详情、日志证据、限制和当前 payload/kernel SHA 见最新 [docs/CURRENT_STATUS_20261220.md](docs/CURRENT_STATUS_20261220.md)、[docs/CURRENT_STATUS_20261218.md](docs/CURRENT_STATUS_20261218.md) 与 [docs/CURRENT_STATUS_20261216.md](docs/CURRENT_STATUS_20261216.md)。

## 3. 关键硬件事实（只读实测）

- **SoC**：SM8750（`sun` v2，`soc_id=0x26a`），机型 `xiaomi,miro` / `REDMI K80 Pro`
- **面板**：`qcom,mdss_dsi_o11u_42_02_0b_dsc_cmd`，1440×3200，cmd mode + DSC 1.2，4 lane，30 bpp，默认 120 Hz；reset GPIO 98，ESD GPIO 87，亮度 `bl_ctrl_dcs`（max `0x3fff`）
- **触摸**：Focaltech FT3683G（`focaltech_ts`，`ac0000.qupv3_1_geni_se/a88000.spi/spi0.0`，19 MHz）；IRQ GPIO 162，reset GPIO 161；固件 `focaltech_ts_fw_miro.bin`（114,688 B）
- **Wi‑Fi**：`17cb:110e`（`mhi_110e_00`），固件目录 `/vendor/firmware_mnt/image/peach/`，默认 BDF `bd_p81.elf`
- **引脚**：`wlan_en=GPIO16`、`sw_ctrl=GPIO18`、`wlan_sw_ctrl=GPIO19`、`clkreq=GPIO103`、`BT_EN=PM8550VE GPIO3`（与 K90 一致）
- **PCIe RC0**：parf `0x1c00000`、phy `0x1c06000`、dm_core `0x40000000`（ELBI `+0xf20`，iATU `+0x1000`）；BAR0 2 MiB
- **帧缓冲**：splash / GOP `0xfc800000`，大小 `0x2b00000`（与 K90 同址同大小）

详细来源与提取命令见 [`docs/J123_FACTS.md`](docs/J123_FACTS.md) 与 [`docs/EXTRACT.md`](docs/EXTRACT.md)。

## 4. 仓库结构

| 路径 | 内容 |
|---|---|
| `docs/` | 迁移计划、评估、UEFI/内核 bring-up 记录、硬件取证与各阶段实验笔记（`MIGRATION_PLAN.md`、`K90-MIGRATION-ASSESSMENT.md`、`UEFI_BRINGUP_L0.md`、`J123_FACTS.md`、`EXTRACT.md`、`SESSION_NOTES_*.md`） |
| `scripts/` | bring-up 期间的一次性分析、打补丁、打包与取证脚本（`.py`/`.sh`/`.ps1`/`.s`/`.c` 及少量配置 `*.toml`、`*.json`） |
| `assets/` | `miro` 板级事实源文件副本：DTS、面板/触摸/显示/Wi‑Fi 驱动源码、MHI 私有头与 glue |
| `patches-local/` | 内核源码改动快照与 `.patch`（`bsd_init`、`SourceStorage`、`OSKext`、`RamoopsLog`、`corecrypto` 等） |
| `board/` | 板级组件源码：`miroPkg/`（UEFI 进度色驱动 `MiroProgressDxe`）、`mu/`（`MiroWdtTest` 看门狗驱动）、`k90-boot/`（`miro` 版 stage0）、`unixnu/`（UniXNU 设备/profile 模板与骨架脚本） |
| `ios26-23G90/` | 23G90 根镜像策略工具（`make-policies.py`、`scan_23g90.py`、`swap-23G90.sh`、`99-restore-23F84.sh`、元数据） |
| `patches-local/current-20261216/` | 2026-12-16 当前源码快照：`xnu/files/{bsd/dev/annibale,bsd/dev/pk,bsd/dev/mhi,osfmk/arm64/loader_return.c,iokit/Kernel/MiniFramebufferYuv.inc}`、`xnu26/files` + `patches`、已打补丁的 `bootargs.c`、本次构建脚本与 BlueTool/launchd 配置 |
| `docs/CURRENT_STATUS_20261220.md` | 持久化双系统启动、APFS 离线扩容 64 GiB、前摄方向修复与相机限制 |
| `docs/PREP_TORCH_BACKLIGHT_20261220.md`、`patches-local/current-20261220/torch-backlight/` | 手电筒与亮度调节的离线准备说明、K80 校准补丁源码（待上机验证） |
| `docs/PREP_K90OPT_20261220.md`、`patches-local/current-20261220/k90opt/` | K90 v0.3.3 六项通用优化离线准备说明与 K80 实际改动补丁（待上机验证） |
| `docs/VALIDATION_20261221.md` | 候选 C 真机验收记录：通过项、未见阈值/压力项及壁纸保存失败证据 |
| `docs/K90_THERMAL_ALIGN_20261221.md`、`patches-local/current-20261221/k90full-thermal/` | K90 v0.3.3 完整 CPU/GPU 温控与 3532/4320 MHz 满频对齐说明、启动验证与 K80 内核补丁 |
| `docs/WALLPAPER_BUILTIN_FIX_20261221.md`、`patches-local/current-20261221/wallpaper-fix/` | 系统内置壁纸加载失败的两个根因、修复与真机验证，以及 K80 Metal 纹理用途补丁 |
| `docs/CURRENT_STATUS_20261216.md` | 已修复功能总表、关键修复、日志证据、限制与当前基线 |
| `scripts/apfs_grow.py`、`scripts/make_boot_dual.py` | 离线 APFS 容器扩容补丁生成器、独立启动镜像合成脚本 |
| `scripts/dualboot_ios_switch/`、`patches-local/current-20261220/` | KernelSU Android→iOS Action 与 K80 xnuloader 持久化/槽识别源码 |

> 历史脚本可能保留过程记录中的本机路径占位；新增脚本已改为命令行参数，不依赖本机目录。复用前请按本机环境修改。

## 5. 未纳入仓库的内容

以下内容体积大、属于第三方专有材料或仅与本机相关，已通过 [`.gitignore`](.gitignore) 排除，不在仓库与任何分发物中：

- 系统镜像、引导镜像与固件：`*.img`、`*.bin`、`*.efi`、`*.fd`、`*.elf`、`*.macho`、`*.xnup`、`*.apfs`、`*.apk`、`*.ipa` 等
- Apple 专有二进制及从 IPSW / 本机提取的密钥、策略、内核缓存、Userland 等产物
- 本机参考仓库克隆、构建树、IPSW 解包、固件模块清单、帧采集与实验日志等过程目录
- 构建与实验日志：`*.log`、`*.dis`、`*.o`、`*.out`、`*.txt`

## 6. 参考与致谢

- [iola1999/hackios-redmi-k90-annibale](https://github.com/iola1999/hackios-redmi-k90-annibale)：K90 的 iOS 26 发行工程，本项目的基线与结构参照
- [oosexgang](https://github.com/oosexgang)：HackiOS 内核（XNU 移植）、loader、用户态适配与图形工具
- [Project Silicium](https://github.com/Project-Silicium)：Mu‑Silicium UEFI

## 7. 许可

本仓库的原创脚本、补丁与文档采用 MIT 许可证，见 [`LICENSE`](LICENSE)；`assets/` 等源自第三方项目的文件版权归各自作者所有，沿用原项目许可。

## 8. 免责声明

- 本项目处于实验阶段，按现状提供，不附带任何明示或默示的担保。
- 解锁 bootloader、修改分区表或刷入第三方镜像存在风险，可能导致数据丢失、设备无法启动或影响保修；操作前请自行完整备份并评估风险。
- 作者与贡献者不对因使用或误用本项目及其脚本而产生的任何直接或间接损失承担责任。
- 本项目与 Apple Inc.、Xiaomi / REDMI、Qualcomm 均无关联；仓库不包含也不分发任何 iOS 系统文件与厂商固件，相关文件须由使用者自行合法获取并遵守对应许可协议。
