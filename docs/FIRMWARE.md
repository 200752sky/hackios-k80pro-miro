# miro 本机固件提取与根盘集成

在 [构建环境](../BUILD.md) 中使用 Python 3.10+。只处理可信的本机材料。脚本不连接手机，不改动原始固件，不上传镜像。固件、校准数据和生成的清单请留在仓库外。

## 已有暂存目录

配置中的 `root_tree` 指向已经编译的用户态根目录，须有真实的 fw 目录。准备一个不存在的输出目录。下面两条命令任选其一。

```sh
cfg=../miro-build/config.json
python3 tools/firmware.py "$cfg" /path/to/old-root.apfs ../fw-result
python3 tools/firmware.py "$cfg" /path/to/miro-files ../fw-result
```

第一种输入是同机 24 MiB annibale 根盘，工具只读取 fw 下的指定文件。若只有启动镜像，先按 [root.apfs 教程](ROOT_APFS.md) 提取。第二种输入是已从自己的 Android 备份或固件中导出的文件目录，按文件名递归匹配。不要传入含多种机型的目录。相同文件名内容不同时工具会停止。

| 资源 | 输入及限制 |
| --- | --- |
| GPU | gen80000_zap.mbn 来自本机。gen80000_aqe.fw、gen80000_gmu.bin、gen80000_sqe.fw 及许可可由已固定版本的 firmware-gen8 提供 |
| Iris | vpu35_4v.mbn，检查 ELF 标识 |
| 前摄 | 原始模块重命名为 ov20b40_front.bin，导出 mode 4，或提供 camera-ov20b-front-mode4.tab |
| 后摄 | 原始模块重命名为 ovx8000_wide.bin，导出 mode 24，或提供 camera-ovx8000-wide-mode24.tab |
| ISP | 可选 camera-ov20b40.isp 和 camera-ovx8000.isp。仅接受 RWCISP02，缺失时不生成替代参数 |
| Wi-Fi | 可选 caldb.bin，只用本机数据 |
| ADSP | 内核从 UFS 的 FAT16 固件分区读取 adsp 和 adsp_dtb。按下节单独校验 |

相机导出针对已核对的两份 miro 模块，输入和输出都检查 SHA-256。工具在导出期间适配 400 字节的模式记录，随后恢复原解析器。未知模块版本须先独立验证，不能仅改文件名。输入目录可使用不同子目录，但不应混放其他版本的模式表。

工具复制暂存目录，按来源、暂存树、上游 GPU 目录的顺序补全资源，生成 24 MiB 的 `root.apfs`，再从镜像回读并逐文件比对。输出 `firmware.json` 记录实际文件的 SHA-256。把配置中的 `root` 改为新根盘的路径后再打包。若加入音频后空间不足，应检查布局，不要截断固件。

## 新建用户态

准备好 23G90 系统材料，使用未修改的上游 build.sh 和新的工作目录。下列命令从同一来源集成固件，避免手工修改上游相机检查。

```sh
python3 tools/miro.py "$cfg" stage --firmware /path/to/miro-files
python3 tools/firmware.py "$cfg" /path/to/miro-files ../fw-result
```

需要联检时，两条命令都可加 `--audio /path/to/adsp-verified`，只校验，不嵌入。第一步使用临时脚本替换上游针对 annibale 的相机导出循环，并在生成镜像前安装已校验的 miro 资源。请使用干净的工作目录，移走旧的 root26.apfs 和 system26.apfs。第二步固定根盘容量，检查内容。

## ADSP 音频固件

使用自己设备对应的 K80 Pro 线刷包。分片在 modem.img 的 image 目录，dsp.img 是另一套文件系统。这里的内核通过 annibale_ufs_fat16_fw_read 读取，参见 [驱动](../patches-local/current-20261218/xnu/files/bsd/dev/annibale/annibale_adsp.c)。导出仅用于本地检查，不会改变手机的固件分区。

```sh
python3 tools/adsp.py /path/to/images/modem.img ../adsp-verified
```

读取 FAT 镜像需安装 mtools（mcopy）。也可将第一个参数换为已提取的 image 目录。输出必须是新目录。工具读取两份 32 位 ELF MDT 的程序头，按非零文件长度检查每个分片，回读并保存 manifest.json。大小和哈希检查不能确认签名或设备兼容性。

实测 K80 Pro 4.0.3.0 线刷包提取 60 个文件，合计 29,964,206 字节。主固件的 b27 和 b55 是零长度段，无需补齐。缺少 b56 或 adsp_dtb.b01 会报错。旧版 --audio 不带参数的写法已取消，整套固件超过 24 MiB 根盘容量。

## 已测范围

M1 已从两份原始模块导出模式表，与旧根盘两份表完全一致。使用现有 M1 暂存树及 GPU、Iris 资源打包并回读 9 个文件。另用旧根盘和最小测试目录验证 11 个文件的迁移，包含前摄 ISP 与 caldb.bin。缺失 ADSP 时显式请求音频会停止。stage 临时脚本通过语法检查，尚未完成带固件的全量 stage 和实机验证。
