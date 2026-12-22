# K80 Pro（miro）的 root.apfs

这里的 `root.apfs` 是启动时挂载到 `/annibale` 的小型 APFS 镜像。它随内核放在 XNUP 的 `ramdisk` 条目中，包含 `sbin/init`、`etc/rc`、`LaunchDaemons/`、`bin/`、`lib/` 和 `fw/` 等。iOS 系统卷和持久化数据卷单独管理。不要把这个文件直接写到 boot、系统或数据分区。

本仓库提供本地提取、重建和校验工具。请使用自己的 miro 启动包和有权使用的文件，保留原件。根盘包含固件及设备相关内容，Git 忽略 `*.apfs`。仅凭本仓库无法生成完整可启动的系统。

## 1. 从已有镜像取出根盘

在仓库根目录使用 Python 3.9 或更高版本。以下文件名为示例，所有输出都必须是新文件。任选一个输入。

```sh
python3 scripts/root_apfs.py boot-ios-dual.img -o root.apfs
# 或从 standalone 包提取
python3 scripts/root_apfs.py standalone.bin -o root.apfs
```

省略 `-o` 可只读检查原始 APFS、XNUP 或 boot 镜像。Windows 可将 `python3` 换为 `py -3`。工具仅支持这里验证过的布局，输入上限为 128 MiB。

| 层级 | miro 布局 |
| --- | --- |
| boot 镜像 | 4096 字节头，gzip 解压后跳过 176 字节 shim 和 3 MiB UEFI，再读取 XNUP |
| XNUP | 依据条目名称定位 ramdisk，数据按 16 字节对齐 |
| root.apfs | 6144 × 4096 字节，24 MiB，卷名 annibale |

校验包括容器和卷超级块的 Fletcher 校验和，不能替代全盘文件系统检查。若有可信的原始摘要，加上 `--sha256` 核对全部根盘字节。下面的值**仅适用于 [fix8 基线](K90_THERMAL_ALIGN_20261221.md)**。其他版本及重建产物应记录各自的摘要。

```sh
python3 scripts/root_apfs.py root.apfs --sha256 96eee23934d2f88302d75c44ed4b70dd0225bdff461517ad0d827b6ef51f736c
```

## 2. 在 Linux 或 WSL 中重建

先获取本次核对过的 [APFS 工具](https://github.com/iola1999/hackios-xnu-userland/tree/481e41f936fc235c37cff278f682492b9750e0e7/tools/apfs)。在 Linux 文件系统中执行，保留权限与符号链接。只处理可信镜像和工具。

```sh
git clone --filter=blob:none --no-checkout https://github.com/iola1999/hackios-xnu-userland.git ../miro-userland
git -C ../miro-userland checkout 481e41f936fc235c37cff278f682492b9750e0e7 -- tools/apfs
tools=../miro-userland/tools/apfs
python3 scripts/rebuild_root_apfs.py "$tools" root.apfs rebuilt.apfs
```

替换已存在的普通文件时，左侧是卷内绝对路径，省略挂载点 `/annibale`。右侧是已为目标系统构建的本地文件。可重复传入 `--file`。

```sh
python3 scripts/rebuild_root_apfs.py "$tools" root.apfs updated.apfs \
  --file /lib/libannibale-media.dylib=./libannibale-media.dylib
```

工具先在临时目录重建，再逐项比对路径、类型、权限、属主、组、文件内容和符号链接目标，并核对根目录权限。若有未指定的差异，停止输出。时间戳、UUID、扩展属性及物理块布局不保证保留。此流程仅适用于这种小型启动卷。

如果已有完整的 miro 用户态暂存目录 `root/`，可以跳过提取，直接执行下列打包步骤。暂存目录的来源见上游 [userland/build.sh](https://github.com/iola1999/hackios-xnu-userland/blob/481e41f936fc235c37cff278f682492b9750e0e7/userland/build.sh)。请使用匹配本机的程序、配置和固件。使用空的输出目录，避免覆盖已有文件。

```sh
mkdir build-root && python3 "$tools/mkapfs.py" -z --plain fw --blocks 6144 \
  -o build-root/root.apfs annibale=root
python3 scripts/root_apfs.py build-root/root.apfs
```

## 3. 替换独立 XNUP 包中的根盘

```sh
python3 scripts/root_apfs.py standalone.bin --replace updated.apfs -o updated.bin
python3 scripts/root_apfs.py updated.bin -o extracted.apfs
cmp updated.apfs extracted.apfs
```

替换仅支持同尺寸的独立 XNUP，原包中 ramdisk 以外的字节保持不变。输出仍是 XNUP，不能直接作为 Android boot 镜像刷入。脚本不写设备，也不更新 boot 封装或 AVB 尾部。结构校验通过后仍需单独验证用户态、内核与固件的兼容性。

## 本地回归测试

```sh
python3 scripts/test_root_apfs.py boot-ios-dual.img standalone.bin root.apfs
```

传入同一构建的三个原件。测试会检查提取一致性、替换范围、错误摘要、损坏输入和禁止覆盖已有文件。
