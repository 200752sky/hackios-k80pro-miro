# miro（Redmi K80 Pro）→ K90 / iOS 26 树迁移计划（路径 A）

> 目标：保留「Android 保底 + 仅 fastboot boot」的前提下，把 miro 的板级事实注入 K90 的 iOS 26 技术栈；
> iOS 17 版本（ipados-17.7.11-21H461）**原地不动**，iOS 26 作为 unixnu 启动器里的新目标并存。

## 0. 结论与前提

- 采用路径 A：以 `iola1999/hackios-redmi-k90-annibale`（REDMI K90 / SM8750 / annibale，iOS 26.6.2 23G90 + XNU 12377）为基线，
  把 miro（Redmi K80 Pro / SM8750 / sun 家族）的板级差异当作「换板工作量」补进去。
- **能直接复用的（K90 已付出成本）**：SM8750 平台层（GICv3+ITS、arch timer、PSCI/SMP、UFS、apps_smmu、APFS/nvram/panic 落盘）、
  Adreno 830 图形栈（Mesa/ir3 + AnnibaleMetal）、**原生 ath12k + LinuxKPI 的 Wi‑Fi 架构**、Apple80211 三种结构体布局、Cryptex 嫁接、
  工具链（IPSW/AEA、mkbootimg、mkapfs、GPT 主备表）、`tools/k90auto` 无人值守测试。
- **必须重做（没有捷径）**：miro 的 UEFI PlatformPkg、合并 DTB、1440×3200 面板（K90 的 P11 是 1156×2510）、Focaltech 触摸
  （K90 是 Goodix）、以及所有板级 GPIO/PMIC 表。
- 好消息：miro 与 K90 的 **SoC 完全相同（SM8750）**，Wi‑Fi 也是同一颗 WCN7850，且 **Wi‑Fi 相关 TLMM 引脚号与 K90 一致**：
  `wlan_en=GPIO16, sw_ctrl=GPIO18, wlan_sw_ctrl=GPIO19, clkreq=GPIO103`，`BT_EN=PM8550VE GPIO3`；PCIe RC0 寄存器布局（parf `0x1c00000`、phy `0x1c06000`、
  dm_core `0x40000000`、ELBI `+0xf20`、iATU `+0x1000`）与 K90 的 annibale 映射注释**逐项相同**。→ Wi‑Fi 的迁移成本可能接近零。

### 0.1 先做三个只读判定（不改手机、不刷分区）

| # | 判定 | 方法 | 影响 |
|---|---|---|---|
| J1 | miro 的 WCN 芯片是 peach 还是 kiwi（同 WCN7850？） | 从本机 `modem_a` 分区/固件包看 `image/` 与 `bdwlan*.elf`、`amss*.bin`、`phy_ucode*.elf` 命名 | 若同芯片：ath12k 参数表/QMI/MLO 直接复用；不同芯片：按周计 |
| J2 | miro 的 DTB/dtbo 与 UFS LUN 布局 | 从本机 `vendor_boot_a`/`dtbo_a` 备份合并 DTB（fdtoverlay），dtc 反编译；`ls /dev/block/by-name` | UEFI/loader 的 memory map 与分区表前提 |
| J3 | 面板 DDIC 与触摸连线 | 面板 DDIC ID（内核读 DSI/BL 日志）、触摸为 Focaltech FT3683G SPI（已确认） | 显示/触摸驱动的工作量下界 |

## 1. 步骤①：硬件事实提取（产物已生成）

已落盘：`_wifi/ios26/`

| 产物 | 内容 | 来源 |
|---|---|---|
| `extract_miro_hw.py` | 一键提取脚本（只读本地源码，不碰手机） | — |
| `miro_hw_profile.json` | 结构化硬件事实（板级/显示/触摸/Wi‑Fi/复用清单/仅 miro 项） | dts、PaganiPeripherals.h、PaganiPanel.cpp、PaganiInput.cpp、WifiBringup.cpp、MiroMhi |
| `assets/` | 9 份待移植源码/DTS 副本（miro.dts、PaganiPeripherals.h、PaganiPanel.cpp、PaganiInput.cpp、NativeLegacyDisplay.cpp、miro_mhi_private.h、miro_glue.c、WifiBringup.cpp、issued-miro.dts） | 上述文件 |
| `EXTRACT.md` | 每项提取的命令、校验值、K90 树落点 | 本文配套 |

### 1.1 已提取的关键事实（可直接查 `miro_hw_profile.json`）

**显示**
- 面板时序（`miro.dts panel-120hz`）：1440×3200@120，hfp 20 / hbp 20 / hsw 4，vfp 20 / vbp 18 / vsw 2。
- MDP `0xae00000`，DISPCC `0xaf00000`，DSI 控制器窗口 `0xae94000`（+0x1000；PaganiPanel 实际读写该窗口）。
- splash/GOP 帧缓冲：`0xfc800000`，大小 `0x2b00000`（与 K90 `splash_region` 同址同大小）。
- GOP 几何：`sheng-fb-geometry=1440x3200`、`sheng-fb-pitch=5760`、`sheng-vsync=120`（当前 iOS 17 走 legacy GOP 路径）。
- DSI 命令窗口寄存器（`PaganiPanel.cpp dcs_write_dbv`）：`0x15c` 测试图样、`0x17c` 长包、`0x3c` DMA、`0x390` lane 状态、`0x4c` DMA 长度、`0x90` 触发、`0x110` 中断、`0x1ec` 复位；亮度 DCS `0x51`。

**触摸（Focaltech FT3683G）**
- SPI：SE 基址 `0x90000`?（见 profile：`0xa90000` + wrapper `0xac0000`），SMMU `0x15000000`（size 1MB，SID `0xa3`）。
- 引脚：`{48,49,50,51}` = MOSI/MISO/CLK/CS，drive `{2,1,2,1}`；`RESET=GPIO161`、`ATTN=GPIO162`；SPI 19 MHz，CS 延时 50。
- 电源：`ldob4` 1800 mV（VRM 0x40800）与 `ldob16` 3100 mV（VRM 0x41900）；RSC `0x16520000`。

**Wi‑Fi / PCIe / MHI**
- 芯片：WCN7850（FastConnect 7800，Wi‑Fi 7）；miro DT 节点名 peach（K90 为 kiwi，待 J1 确认是否同一版本）。
- 引脚与 K90 相同：`dev_sol=203 host_sol=202 clkreq=103 wlan_en=16 sw_ctrl=18 wlan_sw_ctrl=19`，`BT_EN=PM8550VE GPIO3`。
- PCIe RC0：parf `0x1c00000`、phy `0x1c06000`、dm_core `0x40000000`（ELBI `+0xf20`，iATU `+0x1000`）、时钟控制 `0x100000`、pin 寄存器 `0xf100000`。
- BAR0：2 MiB（mask `0xffe00004`），由 `WifiBringup.cpp` stage 4 在 host mem 窗口里定址后映射。

### 1.2 仍需提取（J1/J2/J3 之后）
1. `modem_a` 固件包：`bdwlan.bin`（或 `bd_p11*.elf`）、`regdb.bin`、`m3.bin`/`phy_ucode`、`qdss_trace_config*.cfg`、`wifi-mac`；供 K90 的 `mk-ath12k.sh`/`package.py` 使用。
2. 合并 DTB：`vendor_boot_a` 的 qcom,sun 基础 DT + `dtbo_a` → `fdtoverlay` → dtc 反编译；作为 miro PlatformPkg 的 FdtBlob 输入。
3. 面板 XML：用 K90 的 `tools/dts2panelxml.py` 以 miro 的 DSI 节点生成（注意 miro 是 1440×3200 video/cmd 模式待定）。
4. PMIC 轨表：面板（vdd/vci/vddio/tvdd/avdd）、Wi‑Fi 轨（L1F/L3G/S1D）、触摸轨（已提取 lamp）的实际地址/电压，需从 Android dtbo 或 PaganiPanel/PaganiWifi 日志补齐。

## 2. 步骤②：废弃私有 Wi‑Fi 栈，接管 K90 原生 ath12k

### 2.1 现状（miro iOS 17）
- 私有栈：`drivers/PaganiWifi/Ath12kWifi/src/`（nw_wifi.c/nw_sta.c/nw_mac80211.c 等自写 mini-mac80211 + 站点状态机，~8 万行量级含 deps）
  + `MiroMhi/`（自写 MHI/PCIe bring-up）+ `ctl`/`WifiRddm.c`。
- 结论资产：MHI/PCIe 上电顺序、BAR0/窗口规则、WMI 信用/事件环、RDDM 240 字节表、`pcie_*` 系列等价判定。

### 2.2 目标（K90 树）
- 编译：`hackios-xnu-kernel/tools/mk-ath12k.sh`（Linux 7.0.14 ath12k + wifi7/ 共 33 个文件；不编 pci.c/mhi.c → 用 `wifi/lx/ath12k/lx_pci.c` 顶替）。
- 胶水：`wifi/lx/ath12k/lx_pci.c`（读硬件版本、WCN 参数表、建 CE/DP 环、BAR0 窗口访问、1 ms 轮询）、`lx_mac80211.c`（wiphy work/queue stopped）、`wifi/lx/src/lx_80211.c`/`lx_join.c`（radio/扫描/加入/密钥）。
- 契约：`xnu/files/bsd/dev/annibale_apple80211.c`（iOS 26 的 SCAN_REQ 5528/SCAN_RESULT 2272/ASSOCIATE 908 布局；`wifi_station=1`）。
- 启动参数：`pcie=10 pcie_power=1 pcie_sleep_clock=board pcie_bdf=bd_p11.elf pcie_smps_hpm=1 pcie_bt_en=1 pcie_aop_pdc=1 pcie_rddm=1 wifi_mlo=1 wifi_mac=<本机> wifi_station=1`。

### 2.3 miro 侧处置
- **不移植** nw_wifi.c/nw_sta.c/nw_mac80211.c 到 iOS 26 树（用户明确：废弃手搓栈）。
- **保留判定与数据**：`WifiBringup.cpp` 的 PCIe 时序/窗口、`miro_mhi_private.h` 的寄存器映射、`WifiRddm.c` 的 RDDM 解析、`pcie_*` 诊断，作为 K90 `lx_pci.c` 参数的对照与故障判据。
- 若 J1 确认同芯片：只需把 miro 的 `wifi_mac`、固件文件名、TLMM/PMIC 数值注入 `lx_pci.c` 与 `package.py`；否则替换 ath12k hw_params 表并重做 QMI/MLO 序列（按周计）。

## 3. 步骤③：把 miro 硬件事实注入 K90 驱动框架

### 3.1 显示注入（决定「亮屏」成败）
| miro 事实 | K90 树落点 | 改动 |
|---|---|---|
| 1440×3200@120 时序 | `hackios-mu-silicium/Platforms/Xiaomi/miroPkg`（面板 XML / DisplayDxe）/ `xnuloader/platform_private.h` fb_base+几何 | 新建 miroPkg；`tools/dts2panelxml.py` 生成 panel XML；loader 帧缓冲 1440×3200 stride 5760 |
| splash `0xfc800000`+43MB | `xnuloader/platform_private.h`（`fb_base`）、UEFI `MemoryMapLib` 的 Display_Reserved | 与 K90 同址，直接复用 |
| DSI 寄存器窗口 `0xae94000` | 内核显示驱动（K90 的 `xnu/files/bsd/dev/annibale*`/IOMFB 路径）→ miro 版 | 若走 K90 的 DSI 驱动：换 timing/命令序列；若走 GOP：先复用 K90 的 GOP 路径 + miro 几何 |
| 亮度 DCS 0x51 / 默认值 | K90 的 MiniBacklight/面板服务 | 换默认值与曲线 |
| 面板 PMIC 轨 | K90 的 panel power 表 | 用 J2 的 dtbo 数据替换 |

### 3.2 触摸注入
- 在 K90 内核新增/替换触摸驱动：`xnu/files/bsd/dev/miro_touch`（Focaltech FT3683G SPI 19 MHz，SE `0xa90000`，SMMU SID `0xa3`，RESET/ATTN 161/162，RSC `0x16520000`，轨 ldob4/ldob16）——K90 的 Goodix 驱动保留为模板。
- 用户态：`hackios-xnu-userland/userland/src/services/input26_service.c` 按 miro 的坐标系（1440×3200，edge 48）改映射。

### 3.3 Wi‑Fi 注入（原生 ath12k 侧）
- `wifi/lx/ath12k/lx_pci.c`：替换为 miro 的 PCIe 窗口/BAR0 规则（若与 K90 相同则只改引脚与固件名）；保留 1 ms 轮询与无中断模式。
- `xnu/files/bsd/dev/annibale_lx.c` → miro 版：`pcie=10` 时的内存池、RAM 盘固件路径（bdwlan/regdb/m3 换成 miro 的）、`lx_os_radio_registers()` 返回 BAR0 位置。
- 固件与 MAC：`package.py` 放 miro 的 `bd_p11*.elf`/`regdb.bin`、`wifi-mac`；`wifi_mlo=1`、`wifi_station=1`。

### 3.4 UEFI / loader
- 新建 miro PlatformPkg：GIC/uart/内存映射/panel/触摸/UFS 分区表，依据 J2 的合并 DTB；保留 K90 的 loader 槽位/命令/截图/双系统菜单。
- loader 版本 ≥ v16（低端 DMA 窗口 `0xA8000000` 128 MB，避开 `0x98000000~0xb0010000` 与 miro 的 lost_reg_mem）。

### 3.5 unixnu 启动器集成（iOS 17 不动）
1. 新增 OS profile：`UniXNU/profiles/os/ios-26.6.2-23G90/`（`profile.toml` + `configs/` + `patches/`；从 `ipados-17.7.11-21H461` 复制骨架，换 IPSW 元数据）。
2. 新增设备条目：`devices.toml` 里加 `name = "miro-ios26"`（`board = "miro"`、`os_profile = "ios-26.6.2-23G90"`、`components` 用 K90 树的组件名，`record_state = "experimental"`）。
3. 原 `ipados-17.7.11-21H461` 与其设备条目保持原样；启动器会并列显示两个目标。
4. 构建入口：沿用 K90 的 `xnu26/build-macos.sh` + 本仓 `unixnu kernel` 的打包步骤（新增 miro-ios26 的 payload/kernel 输出目录）。

## 4. 步骤④：亮屏优先策略（先不管 Wi‑Fi）

| 阶段 | 判据 | 失败回退 |
|---|---|---|
| L0 UEFI 起来 | fastboot boot 后出现 Mu-Silicium 菜单/loader 日志；adb 或 USB 命令可用 | 换 loader 版本/内存映射；保留 Android 槽位 |
| L1 XNU 启动 | 内核日志到 `kernel_entry`/平台初始化；GIC/timer/UFS 无 fatal | 用 K90 同 SoC 平台层；逐步打开驱动 |
| L2 帧缓冲点亮 | 屏幕出现帧缓冲内容（splash/文本），背光可控 | 先用 GOP 模式（1440×3200 stride 5760）再上 DSI 面板驱动 |
| L3 面板 DSI 正常 | DCS 命令/亮度生效、无 ESD 复位 | 检查 DSI 控制器基址 0xae94000 与 timing；回到 GOP |
| L4 触摸可用 | input 服务上报坐标，点按位置正确 | 用 K90 goodix 驱动改 Focaltech；SPI 19 MHz/引脚 48-51 |
| L5 桌面可用 | 锁屏→主屏，图标/控制中心可点；120 Hz 稳定 | GPU 用 K90 的 Adreno 830 路径（同芯片） |

**注意**：L2 之前不要碰 Wi‑Fi——任何 ath12k 上电干扰都会把验证链打回起点。

## 5. 风险与未决项
1. **J1 芯片确认**：若 miro 的 WCN7850 是不同版本（peach vs kiwi），ath12k 的参数表/QMI/MLO 要重做（按周计）。
2. **面板 DDIC/模式未确认**：miro 现在是 legacy GOP；K90 是 DSI 命令模式面板。miro 的 DSI 控制器是否真的可用（PaganiPanel 历史记录怀疑 0xae94000 的 control bit0 不亮）是 L2/L3 的最大不确定点。
3. **触摸控制器差异**：Focaltech 协议与 Goodix 完全不同，需要新内核驱动（~2k 行）+ 用户态映射。
4. **UEFI 独立仓**：`hackios-mu-silicium` 不在 K90 主仓，miro PlatformPkg 要另开分支维护。
5. **Android 保底**：所有操作只 fastboot boot 临时镜像；任何分区写入先做 GPT/数据备份。
6. **iOS 26 契约变化**：Apple80211 布局、Cryptex、launchd 缓存等以 K90 `docs/analysis/2026-10-26-ios26-27-kernel-abi.md` 为准，不要沿用 iOS 17 假设。

## 6. 执行顺序（建议）
| 序 | 内容 | 产出 | 估时 |
|---|---|---|---|
| 1 | J1/J2/J3 三项只读判定 | 判定记录 + miro 合并 DTB + 固件清单 | 0.5–1 天 |
| 2 | 拉齐 K90 树（子模块 init）与 iOS 26.6.2 IPSW | 本地可构建的 K90 树 | 0.5 天（含下载） |
| 3 | unixnu 加 ios26 profile + miro-ios26 设备条目（不改 iOS 17） | 双目标启动器 | 0.5 天 |
| 4 | miro PlatformPkg + loader（DTB/内存映射/面板） | L0/L1 通过 | 2–4 天 |
| 5 | 显示点亮（先 GOP 后 DSI） | L2/L3 通过 | 3–7 天 |
| 6 | Focaltech 触摸 | L4 通过 | 2–4 天 |
| 7 | ath12k 接管（注入 miro 事实） | Wi‑Fi 联网 | 2 天（同芯片）～2 周（不同芯片） |
| 8 | 桌面/应用验收 + 回退演练 | 可用 iOS 26 + 一键回 Android | 2–3 天 |

## 7. 下一步（本轮之后立即做）
1. 跑 `python3 _wifi/ios26/extract_miro_hw.py`（已可重复执行）确认产物；把 `miro_hw_profile.json` 作为后续补丁的唯一事实来源。
2. 执行 J1/J2/J3：从本机 `modem_a`/`vendor_boot_a`/`dtbo_a` 备份取固件与 DTB（只读）。
3. 初始化 K90 三个子模块（`git submodule update --init --recursive`）并确认本地能跑 `tools/mk-ath12k.sh`。
4. 在 `UniXNU/profiles/os/` 新建 iOS 26 profile 骨架与 `devices.toml` 的 miro-ios26 条目（先只加配置，不改构建脚本）。
## 8. J1/J2/J3 判定结果（2026-12-01 实测，详见 G:/ios26/J123_FACTS.md）
- J1：miro 的 WCN 是 **peach（17cb:110e）**，K90 是 kiwi（1107）；本地 ath12k 端口已按 **QCC2072** 家族探测（window reg 0x3278），
  固件在 `/vendor/firmware_mnt/image/peach/`（`amss20.bin`、`bd_p81.elf`、`bdwlan.e01…`）。→ ath12k 可复用，改 device id/window/固件名/BDF。
- J2：soc_id 618（Sun v2），已用 `fdtoverlay` 生成 `miro-merged.dtb/dts`（base = Sun v2 SoC + Miro overlay），overlay 含 `qcom,cnss-peach`、`focaltech_ts@0`、`o11u` 面板节点。
- J3：面板 = Novatek **o11u 42 02 0b**（cmd+DSC，1440×3200，120/90/60Hz，reset GPIO98/ESD GPIO87，panel-id O11U），
  已生成 `miro-panel-120hz.xml`；触摸 = Focaltech **FT3683**（SPI a88000，IRQ162/RST161，1440×3200，rx18/tx40），固件/ini 已拉取。
- K90 树已就绪：子模块 `hackios-xnu-kernel`/`hackios-xnu-userland`/`TrollStore` 已 init；`tools/dts2panelxml.py` 可用。
- unixnu 骨架已建：`profiles/os/ios-26.6.2-23G90` + `devices.toml` 的 `miro-ios26` 条目；iOS 17 profile 哈希校验未变。
