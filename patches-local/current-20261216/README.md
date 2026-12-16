# current-20261216 source snapshot

这是 2026-12-16 当前工作版本的源码子集，配合 `../../docs/CURRENT_STATUS_20261216.md` 阅读。

- `xnu/files/bsd/dev/annibale/`：板级驱动（FTS 多点触控、UFS Auto-Hibern8、蓝牙 Brahma、音频/电池/电源/CPUFreq）
- `xnu/files/bsd/dev/pk/`、`xnu/files/bsd/dev/mhi/`：Wi‑Fi `peach` 与 MHI/PCIe
- `xnu/files/iokit/Kernel/MiniFramebufferYuv.inc`：显示/视频路径
- `xnu/files/osfmk/arm64/loader_return.c`：UFS 交还 bool 保护（`loader_jump` reason 13）
- `xnu/files/bsd/sys/annibale_input.h`：`/dev/annibale-touch` ABI
- `xnu26/files/`、`xnu26/patches/`：xnu26 覆盖文件与补丁（含 `annibale_boot_defaults.h`）
- `xnu-src/xnu-12377.121.6/pexpert/gen/bootargs.c`：已打 boot-defaults 补丁的源文件
- `scripts/`：生成 `iter392bs`–`iter392bx` 各 payload 的构建脚本、`boot_wifi_nopoll.py`、重试脚本
- `root/`：BlueTool plist 与 launchd 合并 plist

已排除 `.bak*`、`*.orig`、`__pycache__`、`BUILD/` 以及生成的 21 MB `mhi/caldb_inc.h`；二进制（payload/macho/apfs/ipa）按仓库 `.gitignore` 不提交。
