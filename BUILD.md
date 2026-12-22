# 在主机上构建 K80 Pro（miro）镜像

目标为 SM8750、iOS 26.6.2（23G90）。本页区分两条路线。手中已有同机型的完整启动包，可直接走第一条验证封装。需要修改内核或用户态时走第二条。命令在仓库根目录执行，均不访问手机。

| 已验证项目 | 范围 |
| --- | --- |
| 原版组件重封装 | rot23 原包拆分、重建 XNUP 和 boot、AVB 哈希校验，输出逐字节相同 |
| 源码编译 | M1 独立目录编译内核、相机媒体库和两个 Metal 组件，通过本机签名检查 |
| 候选镜像 | 新内核和三个组件配原根盘其余内容，XNUP 和 boot 打包、哈希检查通过。尚未实机启动 |
| APFS | 从完整暂存目录生成 24 MiB 根盘。System 仅以合成目录测试打包，未验证整套 23G90 系统生成 |

构建机使用 macOS、Xcode 的 iPhoneOS SDK、GNU make（命令名 `gmake`）、`nproc`、Git、Python 3.10+。APFS 和封装也可在 Linux/WSL 运行，使用支持大小写、符号链接、权限和硬链接的文件系统。上游脚本有未加引号的路径，工作目录避免空格。Windows 克隆时使用 `git -c core.autocrlf=false clone`。保留所有本地配置、固件、密钥和产物在仓库之外。

```sh
mkdir ../miro-build
cp config/miro.example.json ../miro-build/config.json
cfg=../miro-build/config.json
```

编辑 [配置模板](config/miro.example.json) 的本地副本。路径相对配置文件解析。跨主机使用时各自维护副本。历史 `scripts/` 下的实验脚本可能引用旧电脑路径或改写文件，常规构建只使用本页列出的入口。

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

将 `root` 指向 `./candidate.apfs` 并把 `out` 换到新目录。依次执行第一条路线的 verify、xnup、boot。若从未拆过包，需自行提供匹配的 cmdline、rdimage、UEFI 和 reference。仓库不含完整 UEFI 工程。

### 3. 从原始材料生成系统卷和根盘

这条路径需要另备完整材料。在新工作目录运行，上游脚本会重建自己的暂存目录。不要用已有数据目录、软链接或原件当作暂存目录。

1. 在配置的 `ipsw_dir` 放置有权使用的 iPhone18,3 23G90 的 `os.dmg`、`systemos.dmg` 和 `appos.dmg`，三者均须可挂载。安装 hdiutil、7zz、rsync。运行 `python3 tools/miro.py "$cfg" fetch`。核对 userland 仓库下 ios26 的 rootfs、system.manifest、cryptex、cryptex-app 和 dyld 缓存。
2. 按上游 userland/build.sh 准备 xnu-clang、签名工具和对应 SDK。检查 `fw-gpu`、`fw-camera`、`fw-iris`、`fw-audio` 等输入。按本机模块选取校准和固件。上游相机规则包含 annibale 的传感器名，不可把其他机型的校准直接套到 miro。需逐项核对启动服务、注入配置和硬件资源。
3. 在 macOS 运行 `python3 tools/miro.py "$cfg" stage`。上游构建暂存树、stage0 和 `userland/system26.apfs`，另有自动定容的 `root26.apfs`。系统卷以 manifest 保留属主与权限，原 launchd 保存为 launchd.ios。此处的 system26.apfs 就是上游 System 产物。确认输出及日志后再使用。不能把它塞入 4 MiB rdimage。
4. 若已有完整的 System 暂存树，配置 `system_tree` 和 `manifest` 后可单独运行 `python3 tools/miro.py "$cfg" system`，得到 `out/system.apfs`。需要已经安装 stage0 的 sysroot，不能用原始 rootfs 代替。
5. 检查 `root_tree`，核对 sbin/init、etc/rc、etc/inject.conf、lib、LaunchDaemons、fw 和相机表。合入所需的 miro 用户态库后运行 `python3 tools/miro.py "$cfg" root`，以 6144 个块重建 `out/root.apfs`。参阅 [根盘细节](docs/ROOT_APFS.md)。

完整的 K80 Pro 预置资源、应用和本机固件未随仓库发布。上游默认配置不能保证还原实机全部功能。系统卷制作和已有设备的数据迁移是两个独立步骤。

## 回归检查

```sh
python3 tools/check_release.py /path/to/original-boot.img \
  ../miro-build/hackios-xnu-kernel/prebuilt/avb/avbtool.py ../miro-build/hackios-xnu-userland
```

在临时目录检查原包拆装、拒绝覆盖和合成 System 打包。验收设备前请阅读 [安装、双系统与恢复](INSTALL.md)。
