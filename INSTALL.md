# miro 安装、备份、双系统与恢复

适用于已解锁、已部署 miro 双系统且有原始备份的测试机。首次从纯 Android 划分空间需要按本机 GPT、容量、文件系统和加密状态另行规划。目前仓库没有验证过的通用首次分区安装器。不要将其他设备的 LBA、GPT、NVRAM 或标定文件写入自己的手机。

## 1. 先核对设备与备份

在 Android 中核对机型、槽位和分区名。只连接一台设备，确认电脑识别的序列号属于本机。

```sh
adb devices
adb shell getprop ro.product.device
adb shell getprop ro.boot.slot_suffix
adb shell ls -l /dev/block/by-name
```

保存个人数据和可恢复的应用备份，单独保存验证过的原厂恢复包。对已部署设备，记录 boot_a、boot_b 的用途和容量，备份两槽 boot、涉及的 GPT 主副表、darwin、darwin_var、darwin_nvram 和设备专属校准。保留一份离线副本。备份 GPT 时须覆盖相应 LUN，按实机逻辑块大小读取。

下例仅在已有 root 的 Android 上以只读方式导出 boot。使用 macOS/Linux 或 WSL 的二进制重定向，先核对路径。若没有相应读取权限，在可信恢复环境备份，勿以空文件继续。

```sh
set -eu
mkdir miro-backup
cd miro-backup
for part in boot_a boot_b; do
  dev=/dev/block/by-name/$part
  bytes=$(adb shell su -c "blockdev --getsize64 $dev" | tr -d '\r')
  adb exec-out su -c "cat $dev" > "$part.img"
  test "$bytes" -gt 0
  test "$(wc -c < "$part.img")" -eq "$bytes"
done
shasum -a 256 boot_a.img boot_b.img > SHA256SUMS
shasum -a 256 -c SHA256SUMS
```

本地校验和用于检查备份文件后续是否变化。还应对照设备端只读摘要或第二次独立读取。已挂载的数据卷会变化，完整分区备份应在离线、未挂载状态完成。只备份 boot 无法恢复数据卷。

## 2. 临时试跑

检查 [构建记录](BUILD.md) 和原包哈希。确认已有兼容的 xnuloader、能回到 Android bootloader，并且系统卷和数据卷布局均匹配。先退出应用并让文件系统正常停机。以下命令只在已进入 xnuloader 的恢复状态使用，传入独立 XNUP。

```sh
fastboot devices
fastboot -s xnuloader stage /path/to/standalone.xnup
fastboot -s xnuloader oem run
```

任一步报错即停。临时启动不会替换 boot 分区，系统启动后仍可能更新数据卷。检查启动日志、桌面、触控、存储、相机、Wi-Fi、睡眠唤醒和再次冷启动。若卡在开机或出现 panic，保存日志并退回原镜像。仅通过主机校验的候选包不应持久化。

## 3. 已有双系统的 boot 更新

原测试机的 [布局记录](docs/CURRENT_STATUS_20261220.md) 是 Android 在 A、loader 在 B。以下示例仅适用于已确认相同布局且已通过临时验证的设备。在 **Android bootloader** 下操作，设备标识应为真实 fastboot 序列号。不要在 fastbootd 或 xnuloader 下写入。

```sh
fastboot devices
fastboot getvar product
fastboot getvar current-slot
fastboot getvar partition-size:boot_b
```

仅当确认 miro、boot_b 原为 loader、容量为 100663296 字节（0x6000000）、文件是完整 boot.img 且原 boot_b 已备份时，才执行下面的写入。先确认电量和连接稳定。若之前处于 A 槽，可保留 A 槽启动，待准备测试时再切换。

```sh
fastboot flash boot_b /path/to/verified-boot.img
```

检查写入成功后按需选择下节的启动槽。不要将 root.apfs、system.apfs 或 standalone.xnup 写进 boot。不要覆盖 boot_a、擦除 userdata 或重新锁定引导加载器。

## 4. 切换和故障恢复

- 已进入 loader 菜单时，音量键选 iOS、Android 或诊断，电源键确认。选择 Android 会切换活动槽。
- 已确认 A 是可用 Android 时，在 Android bootloader 执行 `fastboot set_active a`，成功后执行 `fastboot reboot`。从 Android 返回已验证的 B 槽 loader 时，先 `adb reboot bootloader`，再核对槽位并执行 `fastboot set_active b` 和 `fastboot reboot`。
- B 槽更新后无法启动时，优先回到 A。确认备份哈希和设备身份后，在 Android bootloader 使用 `fastboot flash boot_b /path/to/miro-backup/boot_b.img` 恢复本机原件。恢复成功后再切换测试。
- 如果分区名、容量或 GPT 已变化，或 A 槽也无法启动，停止写入。保存日志、当前布局及备份，按本机原厂救援流程检查。切槽与恢复 boot 都不能修复分区表或撤销数据卷修改。
