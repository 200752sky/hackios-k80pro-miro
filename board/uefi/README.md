# Redmi K80 Pro · miro2 UEFI

本目录提供 Mu-Silicium 的板级源码覆盖层、ACPI 生成器、UniXNU 与 DarwinBootPkg 集成、平台和依赖补丁。目标是生成供 XNUP 封装使用的 3 MiB FD。启动应用、UFS 驱动和 DTB 由本机提供。仓库不分发这三份文件或固件。请保留上游版权声明，第三方组件沿用各自许可。

## 环境和输入

在 Linux 或 WSL 的 Linux 文件系统运行，需 Python 3.12+、Git、Clang/LLD、iasl、nasm 和已完成 Stuart 依赖准备及 BaseTools 构建的 Mu 环境。本次使用 LLVM 21。只使用可信源码包和本地缓存，构建会执行其中的工具。

1. 获取 [Mu-Silicium 固定版本源码包](https://github.com/Project-Silicium/Mu-Silicium/archive/42fe563791e51bf5500c2e470ed294ca0c94b97c.tar.gz)，保留 GitHub tar.gz 的提交标记。需要原始归档，重新压缩可能丢失标记。
2. 按 [上游构建说明](https://github.com/Project-Silicium/Mu-Silicium/blob/42fe563791e51bf5500c2e470ed294ca0c94b97c/Building.md) 准备依赖缓存。缓存根目录下要有 Mu_Basecore、Common/Mu、Common/Mu_OEM_Sample、Binaries、Silicium-ACPI 和 Silicon/Silicium/OpensslPkg/Library/OpensslLib/openssl 的 Git 工作副本。精确版本见 [uefi.py](../../tools/uefi.py) 的 DEPS。脚本检查版本，在新目录中复制依赖和已下载的工具，不修改原始缓存。缓存中的未跟踪文件也可能影响构建。
3. 在一个独立目录放置下表的三份文件。默认选用已核对过的双系统组合。工具校验完整 SHA-256。没有这些输入时不能单靠本仓库生成同一 FD。

| 文件 | 来源及用途 |
| --- | --- |
| loader-phone.efi | 已编译的 miro 双系统驻留 loader，作为 UniXNU 应用进入固件卷 |
| UFSDxe.miro.efi | 本机适配的 UFS 驱动，替代默认板型的二进制输入 |
| sm8750-xiaomi-miro.dtb | 已验证的板级设备树 |

## 自动准备三份输入

在仓库根目录运行。使用自己保存的同版本 miro 双系统 boot.img、原始 FD 或解压后的 FV。工具仅匹配 INPUTS 清单中三个已知文件的长度和完整 SHA-256，不接受其他版本。输出目录必须尚不存在。源包和提取结果保留在本机。

```sh
python3 tools/uefi_inputs.py /path/to/miro-boot.img ../miro-inputs
python3 tools/uefi.py /path/to/mu.tar.gz /path/to/prepared-mu ../miro-fd-build --inputs ../miro-inputs
```

[12 月 23 日实机启动记录](../../docs/BOOT_CHECK_20261223.md)

## 构建

```sh
python3 tools/uefi.py /path/to/mu.tar.gz /path/to/prepared-mu \
  ../miro-fd-build --inputs /path/to/miro-inputs
```

若三份文件已经在缓存中对应的工程路径，省略 --inputs。输出目录必须尚不存在。工具应用补丁，生成 APIC、FACP、GTDT、PPTT 和 DSDT，运行 DeviceBuild.py 的 RELEASE 构建。FD 基址为 0xA7100000，长度为 0x300000。检查通过后将 [配置](../../config/miro.example.json) 的 uefi 指向生成的 miro.fd，按 [构建手册](../../BUILD.md) 继续打包。FD 本身不能直接作为 boot.img 写入。

已从 Git 导出的工程和本地预备缓存编译，输出 3,145,728 字节，SHA-256 为 `17f0ba9f06361d73380ab20edbe25ec580178e275b21305aa8a3e7c7be5da7e1`。构建输出可能随工具链变化。未验证空缓存安装、其他批次设备、此 FD 实机启动或双系统切换。
