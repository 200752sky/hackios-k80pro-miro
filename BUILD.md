# 在主机上构建 K80 Pro（miro）镜像

[miro2 UEFI 工程](board/uefi/README.md) · [ADSP 音频固件提取](docs/FIRMWARE.md#adsp-音频固件)

[本机固件提取、相机模式表生成与根盘集成](docs/FIRMWARE.md)

目标为 SM8750、iOS 26.6.2（23G90）。本页区分两条路线。手中已有同机型的完整启动包，可直接走第一条验证封装。需要修改内核或用户态时走第二条。命令在仓库根目录执行，均不访问手机。

| 已验证项目 | 范围 |
| --- | --- |
| 原版组件重封装 | rot23 原包拆分、重建 XNUP 和 boot、AVB 哈希校验，输出逐字节相同 |
| 源码编译 | M1 独立目录编译内核、相机媒体库和两个 Metal 组件，通过本机签名检查 |
| 候选镜像 | 新内核和三个组件配原根盘其余内容，XNUP 和 boot 打包、哈希检查通过。[12 月 23 日重编版已临时启动至桌面](docs/BOOT_CHECK_20261223.md) |
| APFS | 从完整暂存目录生成 24 MiB 根盘。2026-12-22 在 M1 上用解密后的 23G90 `os.dmg`/`systemos.dmg`/`appos.dmg` 实跑 `fetch → stage`：生成 `root26.apfs`（4,194,304 B，sha256 `4a7bd885…`）和整套 `system26.apfs`（11,076,562,944 B = 2,704,239×4096，sha256 `6f7159d7…`）。该次为流水线验证（缺原厂相机标定，跳过相机 fw 段），详见「2026-12-22 M1 实测记录」 |

构建机使用 macOS、Xcode 的 iPhoneOS SDK、GNU make（命令名 `gmake`）、`nproc`、Git、Python 3.9+（M1 实测 3.9.6 可用）。APFS 和封装也可在 Linux/WSL 运行，使用支持大小写、符号链接、权限和硬链接的文件系统。上游脚本有未加引号的路径，工作目录避免空格。Windows 克隆时使用 `git -c core.autocrlf=false clone`。保留所有本地配置、固件、密钥和产物在仓库之外。

```sh
mkdir ../miro-build
cp config/miro.example.json ../miro-build/config.json
cfg=../miro-build/config.json
```

编辑 [配置模板](config/miro.example.json) 的本地副本。路径相对配置文件解析。跨主机使用时各自维护副本。历史实验脚本已归档到 `scripts/legacy/`（仍含旧电脑绝对路径，仅供查阅，不参与构建；常规构建只使用本页列出的入口）。

## 一、已有启动包的用户

适用于带 AVB 尾部的 96 MiB miro 双系统镜像。先在配置中将 `avbtool` 指到可信的 [avbtool.py](https://github.com/iola1999/hackios-xnu-kernel/blob/832b78b47270351ab0558f05805494ac95943009/prebuilt/avb/avbtool.py)。第二条路线的源码准备步骤也会提供这个文件。

```sh
python3 tools/miro.py "$cfg" split --image /path/to/original-boot.img
python3 tools/miro.py "$cfg" verify
python3 tools/miro.py "$cfg" xnup
python3 tools/miro.py "$cfg" boot
cmp /path/to/original-boot.img ../miro-build/out/boot.img
```

`split` 从可信原件取出六个文件，目标必须都不存在。它检查布局，不验证来源。原件来自已知可用的本机包时，才适合作为对照。保留原件及其哈希。

| 配置字段 | 用途 |
| --- | --- |
| kernel、root | arm64 Mach-O 和 24 MiB annibale 根盘 |
| cmdline、rdimage | 原始启动参数和 4 MiB 引导 APFS。后者与多 GiB 的 System 镜像不同 |
| uefi、reference | 3 MiB miro2 FD 和去掉 AVB 尾部的原始 boot 外壳，用于保留 shim、DTB 和尾部 |
| out | 输出 standalone.xnup 和 boot.img。重复运行时换新目录 |

XNUP 使用 kernel、ramdisk、cmdline、memsize、identity、rdimage 六个条目。固定参数仅适用于本布局。工具校验嵌入载荷，并用 avbtool 检查 96 MiB 封装。该基线使用 AVB `NONE` 和 SHA-256 哈希尾部，没有厂商签名，不能据此认定设备接受镜像。压缩器版本变化也可能导致字节不一致，查清差异后再使用。

## 二、从源码准备组件

### 1. 获取匹配源码

```sh
python3 tools/prepare.py "$cfg"
```

在两个新的同级目录创建 [内核](https://github.com/iola1999/hackios-xnu-kernel/tree/832b78b47270351ab0558f05805494ac95943009) 和 [用户态](https://github.com/iola1999/hackios-xnu-userland/tree/481e41f936fc235c37cff278f682492b9750e0e7) 工作副本。工具应用 12 月 16、18 日覆盖层与 [12 月 22 日增量](patches-local/current-20261222/README.md)，再对 XNU 12377.121.6 应用补丁。不要重复叠加 20、21 日的实验补丁。已有同版本镜像仓库可用环境变量 `MIRO_KERNEL_URL`、`MIRO_USERLAND_URL`、`XNU_URL` 指向本机 Git 路径。失败后保留现场并使用新目录重试。

### 2. 编译内核与媒体组件

在 Mac 上执行。以下使用默认目录名。已配置 SDK 依赖的机器可设 `XNU26_DEPS` 指向同版本已准备的目录，跳过依赖准备。Wi-Fi 脚本需要网络或已校验的 Linux 7.0.14 和 FreeBSD 15.1 源码缓存。

```sh
(
  set -e
  cd ../miro-build/hackios-xnu-kernel
  bash xnu26/deps-macos.sh --stage1
  bash xnu26/build-macos.sh exporthdrs installhdrs
  bash xnu26/deps-macos.sh --stage2
)
python3 tools/miro.py "$cfg" kernel
python3 tools/miro.py "$cfg" media
```

内核入口先生成 ath12k 的 WLFW 消息表。将配置中的 `kernel` 指向 `hackios-xnu-kernel/xnu-src/xnu-12377.121.6/BUILD/obj/DEVELOPMENT_ARM64_BCM2837/mach.development.bcm2837.unstripped`。媒体产物位于 `out/media/`。如果已有第一条路线的根盘，可单独更新三个文件。

```sh
b=../miro-build
python3 scripts/rebuild_root_apfs.py "$b/hackios-xnu-userland/tools/apfs" \
  "$b/out/root.apfs" "$b/candidate.apfs" \
  --file /lib/libannibale-media.dylib="$b/out/media/libannibale-media.dylib" \
  --file /lib/libannibalemetal.dylib="$b/out/media/libannibalemetal.dylib" \
  --file /lib/AnnibaleMetal.bundle/AnnibaleMetal="$b/out/media/AnnibaleMetal"
```

将 `root` 指向 `./candidate.apfs` 并把 `out` 换到新目录。依次执行第一条路线的 verify、xnup、boot。若从未拆过包，需自行提供匹配的 cmdline、rdimage、UEFI 和 reference。UEFI 请按 [miro2 工程说明](board/uefi/README.md) 准备。

### 3. 从原始材料生成系统卷和根盘

这条路径需要另备完整材料。在新工作目录运行，上游脚本会重建自己的暂存目录。不要用已有数据目录、软链接或原件当作暂存目录。

1. 在配置的 `ipsw_dir` 放置有权使用的 iPhone18,3 23G90 的 `os.dmg`、`systemos.dmg` 和 `appos.dmg`，三者均须可挂载。若素材只有加密的 `*.dmg.aea`，可用 `ipsw fw aea <file>.aea -b "<base64 key>" -o <目录>` 解出（`os.dmg`/`systemos.dmg` 各用独立 key；输出为 9.76/5.26 GiB 的 APFS 镜像）。安装 hdiutil、7zz、rsync（`fetch.sh` 要求 PATH 中的 `7zz` 能在本机运行：M1 需 arm64 的 7zz，26.06 实测可用，x64 版在 Apple Silicon 上会报 bad CPU type）。运行 `python3 tools/miro.py "$cfg" fetch`。核对 userland 仓库下 ios26 的 rootfs、system.manifest、cryptex、cryptex-app 和 dyld 缓存。
2. 按上游 userland/build.sh 准备 xnu-clang、签名工具和对应 SDK（本机已有的 `xnu-deps` 可直接软链到 `hackios-xnu-kernel/xnu-deps`）。检查 `fw-gpu`、`fw-camera`、`fw-iris`、`fw-audio` 等输入。注意 build.sh 以自身所在目录为基准读 `../fw-*`，即应放在 `hackios-xnu-userland/fw-*/`（不是 `miro-build/fw-*/`）：`fw-gpu/gen80000_zap.mbn`、`fw-iris/vpu35_4v.mbn`、`fw-audio/adsp.mdt` 等。`fw-camera/` 必须含原厂 `com.qti.sensormodule.annibale_sunny_ov20b40_front_i.bin`、`com.qti.sensormodule.annibale_aac_ovx8000_wide_i.bin` 及对应 `com.qti.tuned.*`，缺了会在编译中途 `exit 1`（无原始标定时只能像下节那样跳过相机段做流水线验证）。按本机模块选取校准和固件。上游相机规则包含 annibale 的传感器名，不可把其他机型的校准直接套到 miro。需逐项核对启动服务、注入配置和硬件资源。
3. 在 macOS 运行 `python3 tools/miro.py "$cfg" stage --firmware /path/to/miro-files`。上游构建暂存树、stage0 和 `userland/system26.apfs`，另有自动定容的 `root26.apfs`。系统卷以 manifest 保留属主与权限，原 launchd 保存为 launchd.ios。此处的 system26.apfs 就是上游 System 产物。确认输出及日志后再使用。不能把它塞入 4 MiB rdimage。
4. 若已有完整的 System 暂存树，配置 `system_tree` 和 `manifest` 后可单独运行 `python3 tools/miro.py "$cfg" system`，得到 `out/system.apfs`。需要已经安装 stage0 的 sysroot，不能用原始 rootfs 代替。注意上游 `build.sh` 打包完成后会删除 `userland/sysroot/`，只保留 `obj/`、`root26.apfs` 和 `system26.apfs`（2026-12-22 实测 system26.apfs 11,076,562,944 B = 2,704,239×4096）；常规流程直接使用 `stage` 产出的 `system26.apfs`，`miro.py system` 只在另行保留的暂存树上使用。
5. 检查 `root_tree`，核对 sbin/init、etc/rc、etc/inject.conf、lib、LaunchDaemons、fw 和相机表。合入所需的 miro 用户态库后运行 `python3 tools/miro.py "$cfg" root`，以 6144 个块重建 `out/root.apfs`。参阅 [根盘细节](docs/ROOT_APFS.md)。

完整的 K80 Pro 预置资源、应用和本机固件未随仓库发布。上游默认配置不能保证还原实机全部功能。系统卷制作和已有设备的数据迁移是两个独立步骤。

## 校验已有的 System 卷

完成源码准备后可以只读检查已有系统镜像。省略 `--image` 时读取配置中的 `out/system.apfs`。

```sh
python3 tools/miro.py "$cfg" check-system --image /path/to/system26.apfs
```

检查单一 System 卷、SystemVersion.plist 中的 iPhone OS 26.6.2 和 23G90、挂载点、两个可执行的 launchd 文件以及 arm64e 主缓存。上游 stage 完成后自动执行同一检查。运行 stage 前请将旧 root26.apfs 和 system26.apfs 移到备份目录。

已用现有 11,076,562,944 字节的 23G90 镜像验证读取，卷内记录 243,890 个文件。另用 annibale 根盘验证了卷类型错误时会停止。文件数量仅供参考。布局检查不能证明所有子缓存、文件内容和签名完整，也不能代替实机启动。

## 回归检查

```sh
python3 tools/check_release.py /path/to/original-boot.img \
  ../miro-build/hackios-xnu-kernel/prebuilt/avb/avbtool.py ../miro-build/hackios-xnu-userland
```

在临时目录检查原包拆装、拒绝覆盖和合成 System 打包。验收设备前请阅读 [安装、双系统与恢复](INSTALL.md)。

## 2026-12-22 M1 实测记录（system 卷从零生成）

环境：M1（macOS 27.0.1）、Xcode iPhoneOS SDK 27.3、Python 3.9.6、Git、rsync、hdiutil、7zz 26.06（arm64）、SDK 依赖目录 `xnu-deps`（软链到原 `~/hackios-xnu-kernel/xnu-deps`）。M1 无 GitHub 直连，`prepare.py` 用 `MIRO_KERNEL_URL` / `MIRO_USERLAND_URL` / `XNU_URL` 指向本机镜像完成。工作目录 `~/miro-build`。

1. **prepare**：`python3 k80rel/tools/prepare.py config.json` → 内核 832b78b + 12-16/18 覆盖层 + `miro-overlay.patch` + `kernel/` + `xnu26/apply.sh`（xnu-12377.121.6 + 92 pieces）+ `rot23-timebase.patch` + `boot-defaults.patch`；用户态 481e41f + `userland/` 覆盖层。成功（内核 138 MiB、用户态 12 MiB）。
2. **输入镜像**（`~/miro-build/inputs/23G90/`，`file` 均为 Apple File System (APFS), blocksize 4096）：
   - `os.dmg` 9,758,048,256 B sha256 `6fd8b6cfea6cdca8b3ef6e6e5847cd12f7a301207cd8c31b1877600d3dfcb2e7`（由 `os.dmg.aea` 解密）
   - `systemos.dmg` 5,261,754,368 B sha256 `48f22bc4e265db11d42f5604f36e77cbac94b5ab372ecf9dceb88079a1aa346d`（此前只有 `systemos.dmg.aea`；用 `systemos183.key` + `ipsw fw aea` 解出）
   - `appos.dmg` 14,680,064 B sha256 `a2feda1141c5ee58eb0fd75660b95a3ba69b52c95f2ecf2eaa2dc4a14bf7ec2b`
3. **fetch**：`miro.py config.json fetch` → `rootfs.slt` + `system.manifest` + `var.skel`；挂载三镜像后 rsync：`done: 14G rootfs, 5.9G cryptex, 15M App cryptex, 5.9G dyld shared cache`。
4. **stage**（`build.sh` env `SYSTEM=1 COMPILE_ONLY="" FLASHBOOT_ONLY=""`）：
   - `compile_targets.py: 59 targets verified (59 compiled, 0 cached up-to-date)`
   - `mkapfs.py: root26.apfs: 1024 blocks of 4096 bytes, 383 free` → 4,194,304 B sha256 `4a7bd88523f53e6780addc42b0567b813e9796ee041ef3f2ea1e2f88f3b1ab9a`
   - `mkapfs.py: system26.apfs: 2704239 blocks of 4096 bytes, 256 free` → 11,076,562,944 B sha256 `6f7159d7592596eb0f45cf88e6bb22f4633a6e641611972d68ff8d3a6135fac4`（offset 0x20 为 `NXSB`，block size 4096，block count 0x29436f ✓）
   - `build.sh` 完成后不保留 `sysroot/`（只留 `obj/` 与镜像），因此 `miro.py system` 此次未单独执行；`stage` 内的 system26.apfs 就是同一套 `System=<sysroot>,manifest=<manifest>` 打包。

**本次为流水线验证，与生产镜像的差异（勿作实机包）：**
- `../fw-camera/` 原始 K90 传感器标定（`com.qti.sensormodule.annibale_sunny_ov20b40_front_i.bin`、`com.qti.sensormodule.annibale_aac_ovx8000_wide_i.bin` 及对应 `com.qti.tuned.*`）不在本机；`build.sh` 原本会 `exit 1`。本次只在 M1 的临时工作树把该检查改为「缺失则打日志并 `continue`」（`build.sh.orig` 已备份），跳过相机 tab/isp 生成。
- `fw-gpu/gen80000_zap.mbn`、`fw-iris/vpu35_4v.mbn` 在本次 stage 启动后才放到 `~/miro-build/hackios-xnu-userland/fw-gpu|fw-iris`，未参与本次镜像（日志：`fw/: 5 files from ../fw-*: none present, absent: gpu camera audio`）；`fw-audio` 仍缺。
- 补齐 `fw-gpu`、`fw-camera`、`fw-audio`（及 miro 本机校准）后重跑 `stage` 才得到可用镜像。
- `hdiutil attach` 在 macOS 27 上只打印弃用警告，功能正常。
