# miro UEFI 亮屏记录（2026-12-01 21:0x 更新）

## 今日进展
- miroPkg UEFI 能编、能被 LK 接受并跳转（fastboot boot OKAY）；
- 已从本机 `uefi_a` 提取 **miro 原厂 DXE**：104 个驱动 + 82 个 DEPEX；
- `Binaries/miro` = miro 驱动替换版（**110 个 .efi + 77 个 .depex 已换成 miro 原厂**），删除指向 dodge 的 `Binaries/annibale` 符号链接；
- miroPkg 的 DXE 列表已按 uefi_a 驱动集合过滤（去掉 miro 没有的驱动）；
- loader 侧 `platform_miro` + `miro.conf` 就绪，loader 镜像包含 BootShim(368B)+UEFI FD(3MB)+loader+miro DTB。

## 真机测试（4 次，全部 fastboot boot，未写分区）
| # | 镜像 | LK 交棒 | loader USB 枚举（60s） | 屏幕 |
|---|---|---|---|---|
| 1 | dodge 驱动 + miro FDT/panel | 是 | 无 | 黑屏 |
| 2 | miro PE32（未换 DEPEX） | 是 | 无 | 黑屏 |
| 3 | miro PE32 + miro DEPEX | 是 | 无（首次轮询误捕 LK 窗口，已修正判据） | 黑屏 |
| 4 | miro PE32 + miro DEPEX + 驱动列表过滤 | 是（7 s 后 LK 离开 fastboot） | 无 | 黑屏 |

## 判读
- LK 交棒说明 BootShim 已执行（LD 载荷被接受）。
- 之后 60 s 没有任何 USB 枚举 → UEFI 早期（PEI/早期 DXE）或 loader 的 USB 初始化之前就停了；黑屏与此一致。
- 驱动替换（110 个）与 DEPEX（77 个）都没有改变现象 → **问题更可能在驱动之前**：内存映射/FD_BASE/DTB 等板级参数，或 miro 的 UEFI 依赖的早期组件（PEI 阶段）不匹配。

## 下一步诊断（按优先级）
1. **核对 miro 的真实内存映射**：从 Android 只读取 `/proc/iomem`（含 XBL/uefi 保留区）与 `/proc/device-tree/reserved-memory`，确认 FD 装载区（当前假设 0xA7100000+0x300000）与 XNU_Payload（0xF0000000）是否与 miro XBL 一致。
2. 若 FD_BASE/大小不对：改 `miroPkg/miro.dsc`、`MemoryMapLib.c`、`Resources/Configs/miro.toml`、`common/devices/miro.conf` 四处后重测。
3. **串口**：miro GENI UART（115200 8n1）接 USB-serial 可看到 UEFI 早期挂起点，是最快的定位手段。
4. 对照实验：用 K90 annibale FD + K90 DTB 在 miro 上 fastboot boot（已备 `handoff-loader-annibale.img`），确认 miro 硬件上 UEFI 核心是否根本可跑。
5. 若内存映射也一致：检查 PEI 阶段（FvUtilsDxe/DDRInfoDxe/PlatformInfoDxe 等 miro 未匹配/替换的组件）以及 `PackagesPath` 中 `Binaries/miro` 的 XBLCore（唯一保留 dodge 的核心驱动）。

## 恢复
- 长按电源 10–15 秒回 Android；未写任何分区。
## 2026-12-01 21:1x 追加：对照实验与诊断桩

### 对照实验（K90 原厂 annibale FD + K90 DTB）
- boot `handoff-loader-annibale.img`：LK 7 s 后交棒，**45 s 内无 USB 枚举、黑屏**。
- 结论：**K90 已知能用的 UEFI 包在 miro 上同样起不来** → 问题不在我们的 miroPkg 驱动/面板，而在更底层（BootShim/UEFI 早期，或镜像装载格式）。

### 诊断桩（stub-diag.img）
- 内容：48 字节 ARM64 代码（PSCI SYSTEM_RESET；若复位返回则把 splash 帧缓冲涂绿并自旋）+ miro DTB，按与 handoff 镜像相同的 mkbootimg 参数打包。
- 判据：
  - 启动后设备**自动回到 Android**（adb 重新出现）→ LK 交棒与镜像执行正常 → 问题锁定在 BootShim/UEFI 早期（内存映射/FD_BASE/PEI）；
  - 依旧黑屏挂住 → **镜像装载/入口格式**问题（LK gzip 解压/地址），需要先修镜像格式。
- 产物：`G:\ios26\stub\stub.img`（962560 B），已复制到 `fbstock/stub-diag.img`。

### 待执行
- 设备恢复 Android 后立即 boot stub 测试；结果决定下一步方向（修镜像格式 vs 修 UEFI 早期/内存映射）。
- 并行建议：准备 UART 探针（miro GENI UART，115200 8n1）以直接看 UEFI 早期日志。

## 2026-12-01 21:4x 追加：boot26.img 解剖 + 进度色驱动

### boot26.img 结构（用户半成品）
- v4 Android boot image（header_version=4，page 4096），kernel 段 = gzip(BootShim 176B + UEFI FD 3MB + FAT32 ESP 160MB)，尾部附加 miro 小 DTB（model "REDMI K80 Pro" / "xiaomi,miro" / "qcom,sm8750"）。
- ESP 内容：
  - `/EFI/UniXNU/unixnu.toml`（启动菜单配置，entry xnu -> Payloads/kernel.macho，initrd=scratch-data.img，args 含 pagani-panel/pagani-touch/offline-mobile-graphics 等）
  - `/EFI/UniXNU/Payloads/kernel.macho`（89,325,568 B，iOS26 XNU 内核）
  - `kernel.macho.adt`（13,352 B，ADT: iPad17,3/J820AP/xiaomi,miro）
  - `scratch-data.img`（1,741,024 B）
- UEFI FD：3MB 未压缩 FV，97 个 PE32 模块；**没有 DisplayDxe、没有 SimpleFbDxe，也没有任何 GOP 驱动** → 黑屏的直接原因；
  USB 驱动齐全（UsbConfigDxe/UsbDeviceDxe/UsbInitDxe/XhciDxe/XhciPciEmulation/UsbfnDwc3Dxe 等），但**全部与 miro 原厂 uefi_a 提取的二进制不一致**（来自 annibale/dodge 的 Binaries）；
  含 UniXNU 应用（GUID 9B665204-A133-47A2-9396-9E2B370A4E25，101,376 B，字符串 "unixnu.toml %a"、"firmware boot option"）；含 BdsDxe 类模块（boot option 字符串）。

### 我们在自己 miro FV 上做的“进度色”实验
- 新驱动 `Platforms/Xiaomi/miroPkg/Drivers/MiroProgressDxe`：GOP 就绪时整屏 **红**，ReadyToBoot 事件 **绿**，ExitBootServices 事件 **蓝**；depex 依赖 GOP。
- 同时把 miroPkg 切回 `USE_CUSTOM_DISPLAY_DRIVER=1`（使用 miro 原厂 DisplayDxe + 我们的 1440x3200 面板 XML）。
- 构建成功（50 images verified），产物 `handoff-loader-miro6.img`（2,379,776 B）；真机 fastboot boot 后 **38 秒自动回到 Android**（此前无进度驱动时 74~76 秒），说明镜像在更早阶段就复位——待用户观察屏幕是否出现红/绿/蓝。

### 下一步（boot26-fixed.img 手术方案）
1. 以 boot26.img 为基础重建 FD：把 miro 原厂 DXE（DisplayDxe 必备、USB/PHY/时钟等 110 个）替换进 FV；补充我们生成的 1440x3200 面板 XML 与进度色驱动。
2. 保留原 ESP（unixnu.toml/kernel.macho/adt/scratch-data.img）与 BootShim/DTB 布局，重新 gzip 封包为 boot26-fixed.img。
3. 上机盲测：看是否出现颜色进度（红→绿→蓝）以及 USB 是否枚举。
