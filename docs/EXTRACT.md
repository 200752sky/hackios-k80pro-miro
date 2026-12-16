# miro 资产提取手册（EXTRACT）

配套脚本：`extract_miro_hw.py`（只读本地源码；可重复执行，覆盖式更新）。
执行：`python3 _wifi/ios26/extract_miro_hw.py`

## 1. 已自动提取（assets/ 与 miro_hw_profile.json）

| 资产 | 来源 | 内容 | K90 树落点 |
|---|---|---|---|
| miro.dts / issued-miro.dts | miroboard-26/dts/miro.dts、deliver-20261130-final/miro.dts | 板级 DTS（面板时序、splash、gpu、ufs、reserved-memory） | hackios-mu-silicium/Platforms/Xiaomi/miroPkg/FdtBlob/ 与内核 DT 覆盖 |
| PaganiPeripherals.h | package.copy-20261106/PaganiPeripherals.h | 触摸（FT3683G）总线/引脚/电源/时钟常量 | 内核 miro 触摸驱动头文件 |
| PaganiInput.cpp | drivers/PaganiInput/PaganiInput.cpp | FTS 协议实现（SPI 19 MHz、RSC、上电时序、坐标） | 新内核驱动 bsd/dev/miro_touch（改写） |
| PaganiPanel.cpp | drivers/PaganiPanel/PaganiPanel.cpp | DSI 命令窗口寄存器、DBV 亮度、电源/复位时序 | 面板驱动/亮度服务（对照） |
| NativeLegacyDisplay.cpp | drivers/NativeMobileDisplay/NativeLegacyDisplay.cpp | 当前 GOP 软件送帧路径（iOS 17 亮屏用的那条） | L2 亮屏阶段参考实现 |
| miro_mhi_private.h / miro_glue.c | drivers/PaganiWifi/MiroMhi/ | PCIe RC0 窗口、BAR0/MHI 映射、上电顺序 | wifi/lx/ath12k/lx_pci.c 参数注入 |
| WifiBringup.cpp | drivers/PaganiWifi/WifiBringup.cpp | PCIe 链路/LTSSM/PERST/时钟/电源完整流程与判据 | lx_pci.c / annibale_lx.c 对照 |

## 2. 仍需手工提取（只读手机/固件包）

### 2.1 J1：Wi-Fi 芯片与固件（决定 ath12k 复用成本）
```
adb shell su -c 'ls -l /vendor/firmware/ | grep -i -E "bdwlan|bd_p|amss|phy_ucode|regdb|qdss"'
adb shell su -c 'find / -name "bd*.elf" -o -name "bdwlan*" -o -name "regdb.bin" 2>/dev/null | head'
```
判据：出现 bdwlan.elf / bd_p11*.elf（WCN7850）→ 与 K90 同源；仅有其他命名 → 进 J1 风险分支。

### 2.2 J2：合并 DTB 与分区表
```
# vendor_boot_a 的 qcom,sun 基础 DT + dtbo_a → fdtoverlay → dtc（K90 同款流程）
dtc -I dtb -O dts -o miro-merged.dts miro-merged.dtb
adb shell su -c 'ls -l /dev/block/by-name/'
```
产物：miro-merged.dtb/dts 放 assets/，作为 UEFI FdtBlob 与内核 DT 注入依据。

### 2.3 J3：面板与触摸实物确认
```
adb shell su -c 'dmesg | grep -i -E "dsi|panel|focal|ft3|goodix" | head -40'
adb shell su -c 'cat /sys/class/backlight/*/max_brightness 2>/dev/null'
```
判据：DDIC 型号/分辨率、触摸是否 FT3683G（PaganiInput 已按它实现）、面板是否命令模式。

### 2.4 固件与 MAC
- wifi-mac（本机出厂 MAC）→ package.py 的 wifi_mac=。
- bd_p11*.elf、regdb.bin、m3.bin/phy_ucode20.elf、qdss_trace_config*.cfg → 内核侧 RAM 盘 fw/。

## 3. 校验与回归
```
python3 _wifi/ios26/extract_miro_hw.py
python3 -c 'import json;print(json.load(open("_wifi/ios26/miro_hw_profile.json"))["display"]["panel_timing_120hz"])'
```
- miro_hw_profile.json 是迁移期间的唯一事实来源：K90 树里的 miro 补丁只引用这里的数据，不要在驱动里写散值。
- 源文件变更（DTS/驱动常量）后重跑脚本即可刷新。