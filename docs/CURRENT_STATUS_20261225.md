# 当前状态 2026-12-25 — K90 最新合并、GPU 绕过、Wi-Fi 清理、蓝牙修复、基带/GNSS 接入中

本页记录 2026-12-25 在 `k90-merge` 分支（K90 kernel tip `12a0a6f` + userland tip `a8aad6d`）上的进展。老的 12-16/12-18 说明仍见同目录历史文档。

## 1. 已解决 / 已验证

### 1.1 K90 最新内核合并与 GPU 空闲 rest 问题

- 新内核（K90 tip `12a0a6f`）的 GPU 空闲内存 rest + RSC unit sleep 在 K80（Adreno 830）上约 10 秒后卡死（`THE GPU DID NOT FINISH`、`MESA submit failed -6`、`AnnibaleGPU client refused`）。
- 新增启动参数 `adreno8_rest=0`（`annibale_bt_hci.c` 同目录 `adreno8/adreno8_hfi.c::adreno8_speed_idle_tick`）只关闭空闲 rest/RSC sleep，保留新版 `adreno8_speed=14`、LLCC、`gmuclk` 调频。仍需后续定位并重新打开 rest。
- 注意：不要用旧 12-24 的 cmdline 配新内核（旧参数 `adreno8_ifpc=1`、`adreno8_speed=10` 等会导致 GPU 约十几分钟后卡死）；正式 cmdline 使用 `adreno8_ifpc=0 adreno8_rest=0 adreno8_speed=14 fb_filter=1`。

### 1.2 Wi-Fi（WCN7880 / pk 栈）修复与清理

- K80 是 WCN7880（17cb:110e），不支持 K90 的 ath12k/WCN7850 驱动；继续使用 pk（Peach）栈。
- 连接失败根因：`PeachWmi.c::create_scan_vdev()` 把 vdev MAC 写死成旧机器地址，改为运行时 `w->mac` 后 2.4G/5G 均能连接。
- 2026-12-25 清理：删除 `mgmt_event join` 每帧调试日志（此前刷爆内核日志环）、去掉 vdev/mgmt tx 调试行；`nw_pk_mgmt_len=40 nw_pk_mgmt_params=1` 写入代码默认参数（可从 cmdline 删除这两个参数）。

### 1.3 蓝牙（Brahma / WCN7880）修复

- 现象：合并 K90 新内核后蓝牙 `bt_ready=0`；日志 `brhbtfw20.tlv` 补丁包 914 片下载到 100% 后芯片不回最后确认，随后无响应。
- 根因：K90 新内核上第 1 次 rampatch 偶尔失败；旧 K80 重试仅拉低 BT_EN 20ms 不足以复位芯片，且未清 RX FIFO。K80 蓝牙驱动在合并时还被 K90 的 WCN7850 `hmt*` 代码覆盖。
- 修复（已提交 `k90-merge`）：
  - 恢复 K80 Brahma 蓝牙驱动（`brhbtfw20.tlv`、`brhbtnv20.bin`、115200 下载、NVM tag17/tag27 关闭 in-band/deep sleep、2ms 分片间隔、NVM 末片 cresp=6 容忍、bring-up 6 次重试）。
  - 重试前 `annibale_bt_uart_reset()`：停止 GENI 序列器 → park GPIO24-27（并保留 EGPIO）→ `mhi_pcie_reset_bt()`（BT_EN 拉低 100ms 再拉高 60ms）→ 清空 RX FIFO → 恢复 UART 引脚。
  - `rom_answers()` 在 oversampling 16→32 之间也执行复位；最后一片等待延长到 3000ms。
  - 使用 K90 tip 的 `UART_READ` 读命令（忽略 break/framing error）。
- 验证：`bring-up attempt 2/6: connected`、`bluetool boot/init done`、`bt: connected to com.apple.uart.sk.bluetooth`、bluetoothd termios 切到 8000000 baud、HCI 命令/事件/ACL 正常；可发现并连接普通蓝牙设备。
- 说明：用本机设置去连另一台 iPhone 时，iOS 会建立经典蓝牙连接、读取对方特性/版本后主动断开（无认证/配对命令）；这是 iPhone 之间不走经典蓝牙配对的设计，不是蓝牙芯片认证失败。真实配件（AirPods/Beats/Apple Watch）请用进入配对模式后测试。
- 调试版本保留了完整 HCI 命令/事件/ACL 打印（上限 4000 条），定稿前可去掉。

## 2. 正在接入：基带与 GNSS/指南针（2026-12-25 晚）

- 之前启动参数没有 `modem=`，内核 `annibale-modem: modem=0 (disabled)`，基带完全没有启动。
- 加上 `modem=3 bb=1` 后（`v29modem`）：
  - `annibale-bb: 22 of 22 services published`、`/baseband` 设备树节点建立；
  - CommCenter / WirelessRadioManagerd 连接 AppleBaseband 服务并枚举 QMI 服务；
  - `annibale-modem: initialized (remoteproc-mss@04080000, dtb=0x9b000000, mpss=0x8ba00000, modem=3)`；
  - 但真 MPSS 卡在设备树加载：`annibale-ipa: PAS_INIT_IMAGE(modem_dtb, pas=38) returned -3145797 ... hdr_pa=0x8cb724000`，`annibale-modem: stage failed (dtb_ok=0)`。
- 原因：SM8750 TZ PAS 拒绝 ≥4GiB 的 metadata header；K90 使用加载器保留的 4GiB 以下 lowdma 窗口（`lowdma=0xc9238000 lowdma_mb=128`），我们的 K80 加载器虽然保留了同一窗口，但没有把这两个参数写进 cmdline（内核日志 `pcie: lowdma= did not parse; using the loader's announced window 0xc9238000, 128 MiB`）。
- 修复候选：`v30lowdma` 在 cmdline 补上 `lowdma=0xc9238000 lowdma_mb=128`（总长 910 B，未超 ~930 B 上限），待上机验证 MPSS READY、SIM、注册、数据与 GNSS/LOC。
- GNSS/指南针：K90 tip 已合入 QMI-PDS↔LOC 桥（`AnnibaleBasebandPds.inc` 等）；K90 文档日常 GNSS 需要 `modem=3 bb=1`。传感器 SSC 日志已出现 `sensors-ssc: QMI resp/ind`，K90 磁力计/指南针链路在 SSC 默认开启；待基带启动后一起验证 CoreLocation 定位与指南针。

## 3. 构建与测试产物（本机路径）

- 公开参考仓库（仅代码/补丁/文档）：`https://github.com/200752sky/hackios-k80pro-miro`（`main` = `k90-merge`）。
- 稳定可用镜像：`work/build35/out/v21mac-persist4.img`（kernel-11 + root images-8 + cmdline v20；Wi-Fi/GPU 正常，蓝牙未修）。
- 蓝牙修复镜像：`work/build42/out/v28hci-persist4.img`（kernel-15，含 HCI 调试日志与 Wi-Fi 清理）。
- 基带测试镜像：`work/build43/out/v29modem-persist4.img`（`modem=3 bb=1`，MPSS 卡 dtb）；下一版 `work/build44/out/v30lowdma-persist4.img`（补 lowdma 参数，待测试）。
- 构建：GitHub 私有仓库 Actions 因账单/消费上限无法启动 runner（"recent account payments have failed or your spending limit needs to be increased"）；公开仓库的 macOS runner 可免费构建 kernel 工作流（不依赖私有固件 release）。

## 4. 待办

- 上机测试 `v30lowdma`：确认 MPSS READY、QRTR 节点 0、SIM/注册/通话/数据（IPA/IMS/WDS）、GNSS 定位、指南针。
- 蓝牙定稿：去掉 HCI 调试打印，保留复位重试逻辑；确认 AirPods/Apple Watch 真实配件配对。
- 其他历史待办：GPU rest/RSC sleep 真正修复、触摸快滑优化、相机图标/卡死、AirDrop/AWDL、充电 12W。
