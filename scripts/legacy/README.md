# scripts/legacy — 历史实验脚本归档

本目录是 2026-12 月前板级 bring-up 阶段的诊断/实验脚本（原 `scripts/` 下，以及 `ios26-23G90/`）。
它们保留了当时的绝对路径（`/Users/wsm`、`/mnt/g/ios26`、`/home/g12233/...`）和对旧产物/旧仓库（UniXNU、miroboard 等）的引用，**仅作历史参考，不参与构建，不要直接运行**。

常规构建与封装只使用仓库根目录 `BUILD.md` 列出的入口（`tools/miro.py`、`tools/prepare.py`、`tools/build_media.sh`、`tools/check_release.py`）以及 `scripts/` 下被引用的工具：
`root_apfs.py`、`rebuild_root_apfs.py`、`test_root_apfs.py`、`apfs_grow.py`、`make_boot_dual.py`、`prepare-miro-gpu-inputs.py`、`build_arm64_env.sh`、`dualboot_ios_switch/`。
