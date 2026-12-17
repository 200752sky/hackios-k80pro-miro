# current-20261218 source snapshot

这是 2026-12-18 夜间完成的最终覆盖层：`xnu/files` + `xnu26/files` 的 vFinal（从 wsm26 构建树导出，已排除 `.bak*`）。
叠加在 `current-20261216` 之上使用；同时带入了当前编译所需的全部后续缺失文件（missing-from-snapshot、MiniIOSurface、adreno8 等）。

## 相比 current-20261216 的关键变化

- **GPU 地址空间修复（K90 `hackios-xnu-kernel` 1e00295 / Dec15）**
  - `xnu/files/iokit/Kernel/{AnnibaleGPU.cpp,AnnibaleGPUMemory.inc,AnnibaleGPUSubmit.inc,AnnibaleGPUWait.inc}`
  - `xnu/files/bsd/dev/adreno8/` 全目录（及 `xnu26/files/bsd/dev/adreno8/` 覆盖层）
  - `gemNew` 改 `TASK_NULL` + `setOwnership(fTask,...)` + `kIOMemoryPageable/Purgeable`；修 `no free span in the GPU's address space`
  - 删除旧 `annibale_gpu_dispatch.c` 末尾 `AnnibaleGPUIdleSpeed` shim（新版 `AnnibaleGPU.cpp` 已有）
- **蓝牙 bring-up retry / termios / Peri 回退**
  - `annibale_bt_hci.c`, `annibale_bt_uart.c`, `annibale_bt_private.h`, `mhi_pcie_power.c` 来自 `bt-retry`（iter392cv-btretry5 的 bring-up retry）
  - `annibale_bt_ios.c` = bt-volprobe 39,231 B 的 termios 版 + 本次 Peri 回退（3 次重试 + 无回包时盲切 8000000）
  - 重试成功路径实测：HCI Reset 收到 7 字节，后续 60/120 s 无 bluetoothd 退出
- **构建所需登记**
  - `xnu-src/xnu-12377.121.6/bsd/conf/files`（较旧快照含 15 条追加：14 个 `bsd/dev/pk/*.c` + `annibale_loader_net.c`）
- 其余来自之前几轮补齐（missing-from-snapshot 30 文件、MiniIOSurface 家族等）均已包含在本目录的 `xnu/files` / `xnu26/files` 中。

## 使用

1. 以 `current-20261216` 的 xnu26 patches 建树（`xnu26/apply.sh` 会在已有目录时退出；当时是手工 `git apply` 93 个 patch，0 失败）。
2. 覆盖 `xnu/files` 与 `xnu26/files` 为本周目录内容。
3. `bsd/conf/files` 使用本快照的 `xnu-src/xnu-12377.121.6/bsd/conf/files`（或确认 patch 04 已包含这些追加）。
4. 准备 xnu-deps/26（deps-macos.sh stage1/2）和 ath12k/wlfw 生成头后 `xnu26/build-macos.sh`。
5. gmake 4.4.1 + `~/bin/nproc` 必需；Xcode 26.5 / macOS 26.7.4 验证。

详细结果与产物 sha256 见 `docs/CURRENT_STATUS_20261218.md`。
