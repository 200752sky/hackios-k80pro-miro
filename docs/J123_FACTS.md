# J1/J2/J3 只读判定结果（2026-12-01，真机 adb 只读）

## J1：Wi-Fi 芯片 = peach（0x17cb:0x110e），不是 K90 的 kiwi（0x1107）

| 项 | miro 实测 | K90 对照 |
|---|---|---|
| PCI 设备 | `0000:01:00.0` → `mhi_110e_00`（17cb:110e） | 17cb:1107（kiwi） |
| 内核侧探测归类 | 本地 ath12k 端口已按 **QCC2072** 家族探测（window reg `0x3278`） | WCN7850（window reg `0x310c`） |
| 固件目录 | `/vendor/firmware_mnt/image/peach/`：`amss20.bin`(6.9MB)、`bd_p81.elf`、`bdwlan.e01…`、`aux_ucode20.elf`、`Data20.msc` | `bd_p11.elf`、`amss.bin` 等 |
| 默认 BDF | 应取 `bd_p81.elf`（K90 用 `bd_p11.elf`） | — |
| 结论 | **同 WCN7850/peach 家族，ath12k 可复用；但 device id、window register、固件名、BDF 必须换**（本地私有端口 qmi.c 已有 peach 的 QMI/TME/QDSS 序列可搬） | — |

- 固件清单已保存：`G:\ios26\device\peach_fw.txt`、`firmware_any.txt`、`firmware_wlan.txt`。
- 蜂窝侧 `modem_a` 未改动；Wi-Fi MAC 在 `/mnt/vendor/persist/wlan/wlan_mac.bin`（Android 侧，后续按 K90 做法用 `wifi_mac=` 注入）。

## J2：合并 DTB 已产出（Sun v2 + Miro overlay）

- 设备身份（只读）：`soc_id=618 (0x26a)`、`machine=SUN`、`revision=2.0` → **Sun v2**。
- 从 `vendor_boot_a`（96MB）提取到 8 个基础 DTB；从 `dtbo_a`（24MB）提取到 Miro overlay（`model = "Qualcomm Technologies, Inc. Miro based on SM8750"`）。
- 已用 `fdtoverlay` 合并（base 选 `Sun v2 SoC` = vb_02）并反编译：
  - `G:\ios26\device\miro-merged.dtb` / `miro-merged.dts`（供 UEFI miroPkg FdtBlob）
  - 原始分块：`G:\ios26\device\fdt\{vb_00..vb_07,dtbo_00}*`
- overlay 关键字节点：`qcom,cnss-peach@b0000000`（peach Wi-Fi）、`bt_peach`、`focaltech_ts@0`、面板 `qcom,mdss_dsi_o11u_42_02_0b_dsc_cmd`、`nvt`。
- 分区尺寸：dtbo_a 24 MiB、vendor_boot_a 96 MiB、boot_a 96 MiB、persist 32 MiB、modem_a 202 MiB。

## J3：面板与触摸

### 面板（Novatek DDIC，o11u 42 02 0b）
- 节点：`qcom,mdss_dsi_o11u_42_02_0b_dsc_cmd`（另有 0a 变体），`panel-name="xiaomi o11u 42 02 0b cmd mode dsc dsi panel"`。
- 模式：**cmd mode + DSC 1.2**，1440×3200，4 lane，burst mode，bpp 30，DSC slice 720×20，clk `1.2 GHz`。
- 三档 timing：**120 Hz（默认，cell-index 0）**、90 Hz、60 Hz；porch 统一 hfp/hbp 8、hpw 12、vfp 16、vbp 6、vpw 14。
- 复位序列 `<1 11ms 0 1ms 1 11ms>`；reset GPIO **98**；ESD GPIO **87**（与 K90 同号）。
- 亮度：`bl_ctrl_dcs`，max 0x3fff（16383），init 0x266；`mi,panel-id=<0x4f313155 0x42020a>`（"O11U"）。
- **已生成 UEFI 面板 XML**：`G:\ios26\device\miro-panel-120hz.xml`（1440×3200 @120Hz，139 条 init 命令）。
- 电源轨节点：`dsi_panel_pwr_supply_o11u`（在合并 DTS 中，移植 UEFI/内核时按它建 rail 表）。

### 触摸（Focaltech FT3683，SPI）
- 控制器：`focaltech_ts`，SPI `ac0000.qcom,qupv3_1_geni_se/a88000.spi/spi0.0`（19 MHz，4 线）。
- 固件/配置已只读拉取：`G:\ios26\device\focaltech_ts_fw_miro.bin`（114688 B）、`miro_focal_thp_config.ini`（18677 B）。
- DT 关键值：irq GPIO **162**（0x2008）、reset GPIO **161**（0x00）、max-x 1440 / max-y 3200、rx 18 / tx 40、super-res 100、FOD 坐标 `<0x25f 0x955 0xe2 0xe2>`、`touch-type=primary`。
- 参考实现：本仓 `PaganiInput.cpp`（FTS 协议/上电）、UniXNU 文档 `docs/drivers/community-nativefocaltechtouch.md`、Linux 主线 `drivers/input/mouse/focaltech.c`（仅鼠标级），**K90 树没有 Focaltech 驱动**（K90 是 Goodix），需要新写 XNU 驱动（~2k 行，可照 K90 goodix 驱动 + 本仓 PaganiInput 移植）。

## 已保存的只读证据
- `G:\ios26\device\`：`dtbo_a.img`、`vendor_boot_a.img`、`fdt/`、`miro-merged.dts/dtb`、`miro-panel*.xml/dts`、`firmware_*.txt`、`dmesg_hw.txt`、`dmesg_panel.txt`、`soc_id.txt`、`block_sizes.txt`、触摸 fw/ini。
- 全程未写任何分区；仅从 block 设备流式 `dd` 到主机。