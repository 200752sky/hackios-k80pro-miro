# 当前状态 2026-12-20 — 双系统启动菜单、APFS 64 GiB 扩容与前摄方向修复

本轮在 2026-12-18 基线之上完成了持久化双系统启动、Android 侧一键切回 iOS，
并将 iOS 数据容器从 15.97 GiB 扩容到 47.97 GiB（iOS 显示总空间 64 GiB、可用约 36 GiB）。
前摄方向已修复，但前摄调色（发灰偏绿）、拍摄延迟与 Video 模式重载仍未解决。

## 1. 双系统与持久化启动

### 1.1 分区布局（LUN 0，4 KiB LBA）

K80 原分区表末尾预留了 iOS 专用空间；本轮把 Android `userdata` 从 200 GiB 缩到 168 GiB，
给 iOS 总区域增加 32 GiB 并重排为：

| 分区 | GPT 改名 | 扩容前 LBA | 扩容后 LBA | 说明 |
|---|---|---|---|---|
| `darwin` | `sda35` | 55653120..59847423 (16 GiB) | 47264256..51458559 (16 GiB) | 整体前移 32 GiB+1 MiB，内容逐字节原样搬移 |
| `darwin_var` | `sda36` | 59847424..64033535 (15.97 GiB) | 51458560..64033535 (47.97 GiB) | 旧容器前移后离线扩容 APFS 容器到 12,574,720 块 |
| `darwin_nvram` | `sda37` | 64033536..64041727 (32 MiB) | 不变 | 2 个 NVRAM bank + panic 日志 |
| `userdata` | `sda34` | 3125248..55653119 (200 GiB) | 3125248..47264255 (168 GiB) | 在线 `F2FS_IOC_RESIZE_FS` 缩到 44,139,008 块 |

- `darwin`、`darwin_var`、`darwin_nvram` 已在实际设备上存在并跨重启保留；照片、TrollStore App、设置与 NVRAM 均随分区搬移保留。
- Android 缩容后仍正常启动：`df -h /data` = `168G total / 118G used / 51G avail`。
- iOS 扩容后：`df -h` `/dev/disk1s1` 与 `/dev/disk1s2` 均为 `64Gi total`，`36Gi avail`。

### 1.2 持久化 boot_b 与启动菜单（无需电脑）

- 传统方式只用 `fastboot boot reference-boot.img` 把 loader 放进内存，再用 `fastboot stage` 上传 payload；断电即失效。
- 现在把**独立载荷**封装进 boot 镜像刷到 `boot_b`：kernel 解压后是 `BootShim + UEFI FD + XNUP(内核+ramdisk+rdimage)`。
  K80 BootShim 将追加载荷地址写到 `0xA7400000`（magic `MIRO`，`[1]`=payload 地址，`[2]`=长度）。
- 修改 `xnuloader`：
  1. `loader_04_fault_payload_nvram.inc` 的 `parse_payload()`：当 `PAYLOAD_BASE` 无 `XNUP` magic 时，读取 `0xA7400000` 交接，若为合法 XNUP 则复制到保留窗口 `PAYLOAD_BASE=0xEB700000` 再按原路径解析。
  2. `slot_choice.h` 的 `boot_image_is_loader()`：除 K90 的 header v1 外，支持 K80 的 header v4 判定——原厂 Android 内核为未压缩 MZ，loader 镜像为偏移 4096 的 gzip（`0x1f 0x8b`）。
- 重新编译 `loader-phone.efi`（`LOADER_VERSION=dual02`）→ 拷入 Mu-Silicium `UniXNUPkg/Application/UniXNU/` → `build_uefi.py -d miro2` 重编 UEFI FD。
- `scripts/make_boot_dual.py` 以 `reference-boot.img` 的 BootShim/DTB/尾部为外壳，替换 FD 并在 FD 后追加独立 XNUP；之后补到 96 MiB 并加 AVB hash footer 再 `fastboot flash boot_b`。
- 启动日志确认：`embedded payload at ... copied to eb700000`、`slot: loader image in boot_a=0 boot_b=1: loader_slot=b android_slot=a`。
- **开机菜单**：冷启动自动显示 iOS / Android / Fastboot Diagnostics；5 秒倒计时，音量上/下移动、电源键确认；默认自动进 iOS。选择 Android 调 `slot_set_active_other()` 修改 LUN0/LUN4 GPT 活动槽并重启，已实测进入 Android 15 `_a`。
- **Android 再切回 iOS**：`boot_b` 是 loader，Android 在 `_a`。Android 侧调用 BootControl AIDL HAL：
  ```sh
  su -c 'service call android.hardware.boot.IBootControl/default 9 i32 1; reboot'
  ```
  AIDL `IBootControl` 按方法字母序编号：1 getActiveBootSlot、2 getCurrentSlot、3 getNumberSlots、5 getSuffix、7 isSlotMarkedSuccessful、9 setActiveBootSlot。
  已做成 KernelSU 模块 `scripts/dualboot_ios_switch/`（`module.prop` + `action.sh`）：KernelSU 管理器 → 模块 → Action 按钮即可切回 iOS。
- 注意：直接从 Android root 手改 GPT 活动槽（复制 loader 的 type GUID/attrs 交换逻辑）曾导致 bootloader 落入 Fastboot；最终可靠方式是调用 BootControl HAL 或 `fastboot set_active b`。

### 1.3 实测流程

```text
Android 用户态 -> KSU Action (setActiveBootSlot(1)) -> 重启
  -> boot_b xnuloader dual02 启动菜单 -> 默认 iOS 或按音量键选 Android
  -> iOS 挂载 darwin (disk1s1) + darwin_var (disk1s2，APFS data)
```

## 2. 离线 APFS 容器扩容工具（`scripts/apfs_grow.py`）

### 2.1 为什么只改 GPT 不够

iOS 内核里 `apfs_container_space()` 报告的总空间 = `ufs_darwin_bytes + data APFS container block_count*bs`，
可用空间 = 数据容器 free blocks。`darwin_var` 容器本身只有 16 GiB；单纯移动或放大 GPT 分区不会增加可用容量，必须扩 APFS 容器。

### 2.2 工具算法

原容器（mkapfs.py 创建，4096 B 块，4,186,112 块，128 chunks）的 live checkpoint XID 3480990，
位于 descriptor 区 block 94 (checkpoint map) / block 95 (NXSB)，ephemeral 对象位于 data ring block 4052..4055
（spaceman 1024、reaper 1025、ipfq 1026、mainfq 1027）。

`apfs_grow.py` 对目标 12,574,720 块（384 chunks，4 CIB，0 CAB，ip_blocks=1164，ip_bm_size=1，ip_bmap_blocks=16）生成补丁：

1. 复制旧容器 chunk 0..126 的 128 个分配位图为新 384 个 chunk 位图；清掉旧容器级 internal pool 范围（旧 ip_bm_base=10104，旧 ip_blocks=390）的已分配位，防 fsck 报 overallocation。
2. 在旧容器末尾（block 4,186,112 起，属于原 chunk 127 未覆盖尾部）分配 1180 块新元数据区：16 块 internal-pool bitmap 槽 + 1164 块 internal pool；标记进 chunk127 位图。
3. 新 internal pool 内：384 个 chunk 位图块（`ip_base+c`）+ 4 个 sealed CIB（`ip_base+384+c`）；重建 spaceman 对象（block 4052），free_count 由位图逐位统计。
4. 重建 reaper/freequeue 对象（ipfq node limit 由 chunks=128 的 1 改为 chunks=384 的 3；mainfq=512 不变）。
5. 新 XID=3480991：重写 checkpoint map（block94，仍映射 4052..4055）与两个 NXSB 副本（block95、block0 备份）：`nx_block_count=12574720`、`nx_next_xid=3480992`。
6. 输出 130 个非零补丁块（`bXXXXXXXX.bin`）及 `manifest.json`；其余新元数据区为全零，在设备上应用前先 `dd if=/dev/zero` 清零。

### 2.3 验证

- 在 macOS 上对补丁后的稀疏 raw 镜像运行 `fsck_apfs -n -l /dev/disk6s1`：
  container superblock / space manager free queues / object map / volume Data / extent ref / allocated space 全部 OK，无 warning。
- 应用到真机新 `darwin_var` 起始 LBA 51,458,560 后，iOS 成功挂载：`64Gi total / 36Gi avail`，已有数据完整，能启动至 SpringBoard。

### 2.4 设备侧执行摘要（已备份前提下）

```sh
# 1) Android 在线缩容 userdata（512 块对齐；44139264 会被 EINVAL，用 44139008）
adb push f2fs-resize /data/local/tmp/ && su 0 /data/local/tmp/f2fs-resize /data 44139008
# 2) 把旧 darwin (LBA 55653120 len 4194304) 搬到 47264256
dd if=/dev/block/sda of=/dev/block/sda bs=1M skip=217395 seek=184626 count=16384
# 3) 把旧 darwin_var (LBA 59847424 len 4186112) 搬到 51458560
dd if=/dev/block/sda of=/dev/block/sda bs=1M skip=233779 seek=201010 count=16352
# 4) 在新 darwin_var 清零 1180 块元数据区并写入 apfs_grow 补丁（按设备侧应用步骤写入补丁块）
# 5) 写回新 GPT primary+backup（userdata/darwin/darwin_var 条目）并 sync
# 6) reboot -> Android 168G；KSU Action -> iOS 64G
```

- 备份保存在独立的本机备份介质（不纳入仓库）：扩容前 GPT 主/备表、原始 `darwin`/`darwin_var` 分区镜像，以及 `apfs_grow.py` 输出的补丁目录（`manifest.json` + `bXXXXXXXX.bin`）。
- 关键 LBA 计算：`f2fs-resize` 需目标 4 KiB 块数按 512 对齐；`userdata` 目标 44,139,008 块对应 `new_userdata_end=47,264,255`。

## 3. 相机 bring-up（2026-12-19~20，部分完成）

- 后摄 Camera.app 原生 UI 可用（替换容器 `C3037B7E...` 与 `57C900C4...` 的 `Camera.app/Camera` 为 `/annibale/Applications/Camera.app/Camera` 100,704 B 版本），后摄拍照正常。
- 前摄 180° 方向：修改 media 注入库的 `camera_device_stream.inc`：
  - 预览仍用 sensor 原生帧（Camera.app 自己会镜像/转正）；
  - 仅 `StillImage` 输出保留 180° 旋转（`isp.turned`）。
  - 实测：预览方向正常、成片方向正常。
- 前摄调色：从 Android `/odm/lib64/camera/` 提取原厂 `com.qti.tuned.miro_sunny_ov20b40_front_i.bin` 与 sensormodule，经 `camtuning.py` 生成真实 CCM/LSC/.isp；并在 `camera_device_worker.inc` 修复前摄曝光元数据为 0 导致 `lux_index()` NaN、`isp_tune()` 从未执行的问题。
- **当前限制**：前摄白平衡在偏绿/偏紫间难以用单组 AWB 参考线同时兼顾中间调与高光（混合光源），LSC 全图网格与 mode4 窗口不匹配故暂时关闭；前摄仍发灰偏绿，拍摄延迟（StillImage 渲染 300–480 ms + 软件 HEVC 编码）未解决；切 Video 模式仍可能触发 backboardd synchronize timeout 重载。前摄发灰偏绿相关实验改动未作为稳定基线发布。

## 3.1 用户现场确认（补充）

- **双扬声器外放**：已验证好用。
- **音量调节**：已验证好用。
- 尚未单独确认：内置麦克风录音、触觉反馈/马达。
- 蓝牙 A2DP 音频仍受 115200 UART 带宽与 AirPods 音量不可调限制，不因外放验证而视为已解决。

## 4. 已知未解决

- 前摄颜色发灰偏绿、前摄拍摄延迟、Video 模式重载（前摄调色实验版未定稿）。
- AirPods 音量不可调（继承 12-18 状态）。
- 无蜂窝网络/5G、传感器、定位、隔空投送、屏幕镜像、CarPlay。

## 5. 仓库新增文件

- `docs/CURRENT_STATUS_20261220.md`（本文）
- `scripts/apfs_grow.py`：离线 APFS 容器 grow 补丁生成器（含本次使用的参数与校验）。
- `scripts/make_boot_dual.py`：从参考 boot 镜像 + 新 UEFI FD + 独立 XNUP 合成 `dual-boot.img`。
- `scripts/dualboot_ios_switch/`：KernelSU 一键从 Android 切回 iOS 的模块 Action。
- `patches-local/current-20261220/xnuloader/{loader_04_fault_payload_nvram.inc,slot_choice.h}`：K80 持久化载荷与 v4 槽识别源码。
