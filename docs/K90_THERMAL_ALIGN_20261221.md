# K80 对齐 K90 v0.3.3 完整 CPU/GPU 温控与满频（2026-12-21）

目标：对齐 K90 v0.3.3 的完整温控放开，而不是只保留上一轮候选的电池温度护栏——CPU 传感器 90/82/95 °C（逐档降频/回落/直接最低档）、GPU 传感器 90/85/95 °C，以及中核 3532 MHz、大核 4320 MHz 的 SCMI 最高档。

## 1. 源码改动

- K90 对应提交：`1e00295`（power: raise CPU/GPU thermal limits and unlock SCMI ceiling）。
- K80 GPU：核对 `xnu/files/bsd/dev/adreno8/adreno8_hfi.c` 已与 K90 一致：`SPEED_HOT_TENTHS=900`、`SPEED_COOL_TENTHS=850`、`SPEED_CUT_TENTHS=950`，`SPEED_BATT_WARM_C=42/REL=40`、`SPEED_BATT_HOT_C=45/REL=43`，Battery cap 逻辑相同；本次无需再改 GPU 源文件。
- K80 CPU：`xnu/files/bsd/dev/annibale/annibale_cpufreq.c` 原保留 `CEILING_MHZ=3100`、`HOT=700/RELEASE=650/CUT=750`，仅电池护栏已移植。本次对齐：
  - `CEILING_MHZ` 3100 → **0**；
  - `HOT_TENTHS` 700 → **900**、`RELEASE_TENTHS` 650 → **820**、`CUT_TENTHS` 750 → **950**；
  - `perf_describe()` 中 `ceiling = out[2]` → `ceiling = 0`，仅当 `cpufreq_mhz=N` 显式设置时覆盖为 `N*1000`，否则使用完整 SCMI 频率表；
  - 电池 42/45 °C 护栏（40/43 °C 回落、2 °C 回滞）原先已与 K90 一致，保持。
- 补丁：`patches-local/current-20261221/k90full-thermal/k90full-cpufreq-k80-repo.patch`。

## 2. Boot args 对齐（满频必须同时去掉旧上限）

- 旧 K80 cmdline 含 `cpufreq_mhz=2400`、`adreno8_speed=10`、`adreno8_floor=5`。仅改内核 CEILING 仍会被 `cpufreq_mhz=2400` 覆盖，因此新镜像：
  - 删除 `cpufreq_mhz=2400`；
  - `adreno8_speed=10` → **`adreno8_speed=14`**（K90 v0.3.3 boot-defaults；K80 GPU 固件表 15 个速度，最高 1100 MHz）；
  - 删除 `adreno8_floor=5`，采用驱动默认 floor=1（160 MHz）；
  - 其余 K80 硬件/手电/亮度/EDR 参数全部保留 (`torch=3 torch_ma=125 torch_max_s=30 fb_dcs=4 bl_trace=1`)。

## 3. 构建与产物

- mac `xnu26/build-macos.sh` 增量编译：`CC annibale_cpufreq.o`，`BUILD_RC=0`，无 error；新内核 `kernel-k90full.macho` 26,475,096 B，SHA-256 `6ccc754555f25576af1c44fd71fec9a4e7280f5f2f7412307ca4de8e7ce5ac9b`。
- 根盘沿用已验证稳定的 fix8 root（IOSurface-only Metal 修复 + 一次性 MobileAsset）：root APFS SHA-256 `96eee23934d2f88302d75c44ed4b70dd0225bdff461517ad0d827b6ef51f736c`。
- standalone payload 55,836,464 B：SHA-256 `3f212c8cc7022a6341e91521ea9c1aecfb8adbb27827e88b2f7cdcbda35b6b62`。
- 启动镜像 `boot-ios-dual-k90full.img` 100,663,296 B：SHA-256 `2a8ea4b0d7bb7c90a67d2fe1ef17af00904d8c4f84276ab367a89d62e8eeb525`；已写入 `boot_b`，当前设备运行此内核。
- 回滚稳定镜像：fix8 `039b4ddf…`（仅温控频率恢复旧版）；原稳定镜像 `e6df0bef…` 未改动。

## 4. 真机验证（03:05 启动）

- 启动日志确认 SCMI 完整表与上限：
  - `cpufreq: SCMI domain 0: 16 levels ... 3072/13 3321/14 3532/15`，`at most 3532 MHz, at least 2400 MHz for 300 ms after a touch`；
  - `cpufreq: SCMI domain 1: 16 levels ... 4089/13 4204/14 4320/15`，`at most 4320 MHz, at least 2438 MHz for 300 ms after a touch`。
  - boot cmdline 确认 `adreno8_speed=14`，无 `adreno8_floor`、无 `cpufreq_mhz`。
- 实际频率占用：启动后首个 30 s 报告 domain 0 出现 3532 MHz 约 20–26%，domain 1 出现 4320 MHz 约 54%；后续窗口仍观测到 3532/4320 MHz，证明并非只打印上限，满频确实被 governor 使用。
- 温控实际动作：domain 0 峰值传感器约 91.9–92.6 °C，domain 1 峰值约 96.9–103.1 °C，日志出现 `domain 0/1 hot ticks` 及 `by temperature` 限档记录（domain 1 在窗口中有 9→37→66→15 次到限），符合 90/82/95 °C 策略；GPU 温度 47–69 °C 未触发 90/85/95 °C 档。
- 空闲冷却：启动活动结束后约 90 s，`cluster 0 71.1 C, cluster 1 64.1 C, GPU 59.2 C`；核心进程 SpringBoard/backboardd/duetexpertd 持续运行，无 panic、无 SMMU fault、无 GPU BO 分配/提交失败、无新核心崩溃。后台仍只有 fix8 已知的每次开机一条 mobileassetd 报告。
- 尚未做：长时间高负载压力/Geekbench；GPU 最高 1100 MHz 未在空闲冒烟中观测到（空闲/突发仅见160–607 MHz，`adreno8_speed=14` 已允许该表最高档），GPU 90/85/95 °C 触发也尚未通过真实高温验证。CPU 90/82/95 °C 动作已由启动后高负载窗口实际触发。


## ⚠ 后续稳定性回退（2026-12-21 04:24）

fix8 + k90full 连续使用约 39 分钟后 GPU BO 分配耗尽：`fd bo new failed` 1536 次、`Mesa would not allocate` 280 次、`submit failed -6`，backboardd ABA（崩溃报告 042447）后无法重新打开 GPU，SpringBoard 循环重启，系统卡在照片墙纸编辑器/App 切换界面。8 分钟压力观察不足以证明长期稳定；该组合不能作为日常镜像。已回滚原稳定镜像并正常启动。
