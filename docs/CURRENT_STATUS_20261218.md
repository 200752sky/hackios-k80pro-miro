# 当前状态 2026-12-18 — 重建内核树、GPU 地址空间修复与蓝牙重试路径修复

今晚在 macOS 26 构建环境恢复后，重新编出 xnu 内核，修掉重建树的 GPU 地址空间耗尽，
并补齐了蓝牙 bring-up retry 后的 HCI 初始化。生产保底仍是 `iter392co-mf2`。

## 结论速览

- **生产保底**：`iter392co-mf2.bin`（52,986,904 B，sha256 `cbbe96a8…1bec5f`），保持不变
- **最新候选**：`iter392cy-periret.bin`（53,594,056 B，sha256 `aaedea1a…74ada9`）
  - kernel：`kernel-iter392cy-periret.macho`（26,457,120 B，sha256 `33f40f87…ac359e`）
  - 组成：重建树 kernel + K90 GPU 内存修复 + bt-retry5 + termios 修复 + Peri 重试/盲切 8M 回退
- **当前设备状态**：停在 `iter392cy-periret` 的 cy2 启动态，蓝牙已可通过重试路径工作（下文）
- **已知未解决**：AirPods 音量不可调（AVRCP/absolute volume 或 A2DP 路由，未定位）
- 重建树内核无法 byte-identical 复现旧基线 `74d1de2d…`（当时源码快照已丢）；仅可近似重建

## 1. 构建环境（wsm26，macOS 26.7.4 / 25G429）

- Xcode 26.5（App Store 安装，17F42），已 `xcodebuild -license accept` / `-runFirstLaunch`；clang 21.0.0，SDK MacOSX26.5
- gmake：GNU make 4.4.1 装到 `/usr/local/bin/make` 并软链 `/usr/local/bin/gmake`；`~/bin/nproc` shim
- xnu 依赖：`xnu26/deps-macos.sh --stage1/--stage2` 已跑完；guest 的 xnu-deps/26 已生成（不提交，现场可重建）
- 构建源码树：`/Users/wsm/hackios-xnu-kernel`（WSL xnu-kernel + xnu-12377.121.6 源码 + current-20261216 快照 + missing-from-snapshot 等补齐）
- 可重建命令（guest）：`cd ~/hackios-xnu-kernel && PATH="$HOME/bin:/usr/local/bin:$PATH" ./xnu26/build-macos.sh`

## 2. 重建树与 GPU 地址空间修复

- 重建树首次能链接后，与基线对比：旧 baseline kernel=25,849,960 B `74d1de2d…22e5a9`；重建 unstripped=25,978,800 B，symbol diff 156。
  原因：23:51 的完整源码快照已不存在，重建树混合了不同日期文件；**不能 byte-identical 复现**。
- 旧重建树跑久后卡 earlyboot：日志约 279 s 出现
  `AnnibaleGPU: reclaim ... refused`、`cameracaptured ... gemNew ... refused: no free span in the GPU's address space`。
- 参考 K90 `hackios-xnu-kernel`（`origin/k90-port` @ 1e00295，最新 GitHub c810294 只改注释/其他特性，无新 GPU 修复）取来 12-15 的 GPU 四件套：
  `AnnibaleGPU.cpp`、`AnnibaleGPUMemory.inc`、`AnnibaleGPUSubmit.inc`、`AnnibaleGPUWait.inc`；
  配套替换 K90 的 `bsd/dev/adreno8/` 全目录（`xnu/files` 与 `xnu26/files` 两份，否则旧 overlay 会覆盖）。
- 关键修复：`gemNew` 从 `inTaskWithOptions(kernel_task, ...)` 改为
  `inTaskWithOptions(TASK_NULL, kIOMemoryPageable | kIOMemoryPurgeable | ...)` + `setOwnership(fTask, ...)`，
  并把 `reclaimSpace` 的 finalRecheck / `adreno8_bo_report_final_no_range` 一起带入；
  此前旧方式会先把 3.9 GB 内核共享地址空间打满。
- 删除旧 `annibale_gpu_dispatch.c` 末尾手写 `AnnibaleGPUIdleSpeed()` 兼容 shim（K90 新版 `AnnibaleGPU.cpp` 已自带，否则重复符号）。
- **验证**：cw1 运行到 `nw: pk: alive [608771 ms]`（约 10 分钟）过程中 `no free span`=0、`gemNew refused`=0；
  对比旧 btry8 在约 279 s 已耗尽。

## 3. 蓝牙：bring-up retry 后的 HCI 修复（末段）

### 3.1 旧 btry1–8 只有 transport 验证

`iter392cv-btretry5`（旧重建树）8 次 boot 都最终 `connected`（4 次 attempt 1，4 次 stall 后 attempt 2），
但后续长跑发现：stall 走了 retry 的 boot 只有 transport connected，bluetoothd 的 HCI 无响应、反复 10 s 退出。
对比：attempt1 直接成功的 btry1/3/4/8 → HCI 发送 69–79 次、RX 5 次、bluetoothd 不退出。

### 3.2 三个额外修复（按发现顺序）

1. **annibale_bt_ios.c 被旧快照覆盖**：`xnu/files/.../annibale_bt_ios.c` 之前是 35,650 B 的旧版，
   没有 bluetoothd termios / 8M baud 逻辑。改用 bt-volprobe 39,231 B 版本 → `iter392cx-btiosfix.bin`。
   attempt1 成功时正常（84 sends / 5 RX / term 0），但 retry 成功后 `bt_peri_switch_8m` 无回包：
   `termios 2400000 -> Peri ... sent=1 got=0 first=00 sw8m=0 baud=115200`。
2. **bt_peri_switch_8m 回退**（在 `annibale_bt_ios.c` 内）：
   - Peri `0x31 00 f1 ff 02 02 15` 无回包时再重试 2 次（共 3 次，每次 300ms）
   - 3 次仍无回包且发出过 → 直接 `annibale_bt_uart_set_baud(8000000)`（盲切）继续
   - 结果：重试路径 cy2 在盲切 8M 后 HCI Reset 立刻拿到 7 字节应答，后续 15/71 字节等正常。
3. 早期还修过：15 个未登记源文件（14 个 `bsd/dev/pk/*.c` + `annibale_loader_net.c`）补进 `bsd/conf/files`；
   `annibale_qrtr_server_find` 旧名 shim、`AnnibaleGPUIdleSpeed` 旧 shim（GPU 新版后已删）等。

### 3.3 最终验证（iter392cy-periret）

- **cy1**（attempt 1 成功）：`bluetoothd gets termios` → `baud switched to 8000000` → HCI 85 sends / 5 RX / term 0 → 正常
- **cy2**（TX stall 208/249 → attempt 2 connected）：
  - Peri 3 次无回包 → `blind 8000000 switch ok, baud now 8000000` → HCI Reset 收到 7 字节 → 15/71/13/17 字节正常
  - 60 s：110 sends / 6 RX / bluetoothd terminated 0
  - 120 s：110 sends / 6 RX / terminated 0，出现 `LE advertising report to bluetoothd`
- 结论：**attempt 1 成功和 attempt 2 重试成功，两条路都能进入可工作的 HCI 状态**

## 4. 已知未解决：AirPods 音量不可调

- AirPods 能连接并有音频 ACL 流量；按音量键后日志 `annibale-audio: the volume: ...` 会变化
  （如 0.000→33.625 dB），同一时刻还出现 `damp: smart amplifier powered on`（本地功放路径）；
  日志未看到 `BluetoothA2DPOutput` 激活或 AVRCP `SetAbsoluteVolume`。
- 待确认：音量只调了本地 speaker/A2DP 路由未真正切，还是 BTAudioHALPlugin 的 absolute-volume 没转发。
- 这属于音频/HAL 问题，与今晚的 BT HCI 修复无关。

## 5. 产物（host）

| 文件 | 大小 | sha256 |
|---|---:|---|
| iter392co-mf2.bin（生产保底） | 52,986,904 | `cbbe96a88981abc8d8223b9ef0bfc21d322b719cc3a5f1007bf7dbf1361bec5f` |
| iter392cw-gpufix.bin | 53,593,848 | `2724b639842023a063e1477c5d6cb35c50d8164b0f24f46e6606c10670f4d6ad` |
| iter392cx-btiosfix.bin | 53,594,056 | `a181f17b83f395710257e0087feb4133b3bb3944e09421630b5697271d92eeab` |
| **iter392cy-periret.bin（最新候选）** | 53,594,056 | `aaedea1a08203f53770d075959d5530db081f32e6c9f97ad8ae1463b3e74ada9` |
| kernel-iter392cy-periret.macho | 26,457,120 | `33f40f87801cd1c1a76aec38858447663818700990e2273a839fd98a5eac359e` |
| 旧基线 kernel | 25,849,960 | `74d1de2de927e29354015257dc38839fa93eb696d65b2641a9d3c2c71722e5a9` |

- 路径：`G:\ios26\work\bt-retry\iter392cy-periret.bin`（壳：`iter392cv-btretry5.bin` 模板，仅换 kernel）
- 日志：`G:\ios26\work\wifi-work\run_btry1..8`、`run_cw1`、`run_cx1/2/4/5`、`run_cy1/2`
- 源码快照：`patches-local/current-20261218/`（xnu/files + xnu26/files 的最终覆盖层，含 tonight 的全部修改）

## 6. 后续

1. AirPods 音量：确认 A2DP 路由 / AVRCP absolute volume 哪一层断；日志抓 `BluetoothA2DPOutput` / `SetAbsoluteVolume`。
2. 若候选核实际稳定，再考虑整理成日用基线；当前仍保留 `iter392co-mf2` 作保底。
