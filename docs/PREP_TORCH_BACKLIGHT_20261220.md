# 离线准备：手电筒与亮度调节（K80，2026-12-20，未上机验收）

本轮只做离线分析与候选构建，**没有刷写或修改手机**。结论与上机步骤如下；待真机验证后再更新支持状态。

## 1. 当前基线的实际状态

- 当前内核已包含 `annibale_torch.c`，日志确认找到了 K80 的 PM8550 flash LED 模块（SPMI slave 1，寄存器 `0xee00`，SPMI arbiter channel 617，模块 type `0x18` subtype `0x07`）。驱动默认创建 `/dev/annibale-torch`，默认电流 125 mA。
- 但现用持久 payload 的 cmdline 没有 `torch=3`；K80 `xnuloader` 只在 `torch=N (N>0)` 时向 iOS 设备树/`MobileGestalt` 发布 `camera-flash`，因此控制中心不显示手电按钮。
- 当前内核也包含 `MiniAppleARMBacklight.cpp` + `MiniFramebufferDCS.inc`；`fb_dcs` 默认即为 4，历史日志已有 `MiniAppleARMBacklight` 请求和 DCS `0x51` 写入记录。也就是说亮度链路不是完全没有，主要问题是面板参数仍沿用 K90 常量、尚未按 K80 面板校准，并且没有完成真机验收。

## 2. K80 设备树事实（完整反编译 DTS）

| 项目 | K80 值 | 与旧 K90 常量差异 |
|---|---|---|
| `qcom,torch_0` / `torch_1` | 各 `max-current-ma=0x7d` (125 mA)，`ires-ua=0x30d4` (12500 uA)，id 0/1 | 旧驱动上限 500 mA -> 125 mA |
| `camera-flash0` | `torch-source` 同时引用 `torch_0`、`torch_1` | 首轮保守只点 channel 0 |
| 面板 `qcom,mdss-dsi-bl-min-level` | `0x0f` (15) | 旧常量 5 |
| 面板 `mi,mdss-fac-brightness-max-level` | `0x1554` (5460) | 旧常量 `0x1a5e` (6750) |
| 面板 `qcom,mdss-brightness-init-level` | `0x266` (614) | 旧测试值 `0x35a` |
| 面板 `qcom,mdss-dsi-bl-max-level` | `0x3fff` (16383)，`bl_ctrl_dcs` | 仅作为面板原始上限，正常亮度滑块按 factory ceiling `0x1554` |

CoreBrightness 的 marketing nits 表（推断 5–400 nits）本次没有改动；需要真机观感再标定。

## 3. 源码补丁（本仓库 `patches-local/current-20261220/torch-backlight/`）

包含修改后的源码快照与统一 diff `torch-backlight-k80.patch`：

- `bsd/dev/annibale/annibale_torch.c`：`TORCH_MAX_MA 500 -> 125`；更新文件头注释为 K80 DTS 事实；仍只操作 channel 0。
- `iokit/Kernel/MiniAppleARMBacklight.cpp`：`kBLValueMin 5 -> 15`，`kBLValueMax 0x1a5e -> 0x1554`。
- `iokit/Kernel/MiniFramebufferDCS.inc`：`DCS_PANEL_MIN 15`、`DCS_PANEL_MAX 0x1554`、`DCS_TEST_LEVEL 0x266`。

没有启用手电双通道；如果 channel 0 已能点亮但亮度不足，下一步再单独编译 channel 0+1 各 ≤125 mA 的候选（需实机先确认 channel 0 行为）。

## 4. 离线候选（本机工作目录与备份介质，不提交二进制）

| 候选 | 内容 | 内核 SHA-256 |
|---|---|---|
| A（诊断/最小变更） | 内核保持现用基线不变；cmdline 追加 `torch=3 torch_ma=125 torch_max_s=30 fb_dcs=4 bl_trace=1` | `77dc8d87a54e6a7c732816938a8369cad713ac47a25ed6cfc8fe96b36d484538` |
| B（K80 校准候选） | 在 A 的参数上重编内核：应用上面三个源码改动；增量编译 RC=0 | `956e78c31872a0fe3a7ee29ccac157776dcb958e0afae84bf564e876a77941d3` |

- 每个候选均生成：独立 XNUP standalone payload、dev payload（用于 `fastboot stage`）与 96 MiB 可启动 `boot` 镜像（含 AVB hash footer，与原持久镜像相同的 salt/partition/rollback index）。
- 离线验证：
  - 用同一只读参考 boot 镜像、同一 UEFI FD、同一原 standalone payload 重建原持久 boot 镜像，SHA-256 逐字节复现 `e6df0bef35633cd3518a8bb027e8c0e3f83ce70ae53e3475d197d2c98aed3142`，证明构建流程可靠。
  - A/B 镜像的 ANDROID! 头、gzip 内核载荷、FD、嵌入 XNUP payload 与 standalone 文件逐字节一致。
  - A/B AVB footer 的原始镜像 digest 独立计算与 footer 中记录一致。
  - XNUP 条目解析通过；cmdline 原 token 全部保留，仅追加 5 个参数。
  - B 新内核与 mac 构建前基线的符号表对比仅见启动索引名称差异（16 行）；`annibale_torch.o` 与包含 backlight/DCS 的 `MiniIOMobileFramebuffer.cpo` 确认重新编译。
- **未上机**：手电按钮是否出现、LED 实际亮度、滑块响应/持久化和 B 的视觉表现均待真机确认。

## 5. 上机步骤与回滚（手机在手边时）

1. 先试 A（内核未变，只验证 `torch=3` 发布 flash identity 与现有亮度行为）。优先非刷写方式：
   ```text
   fastboot boot candidate-A.img
   ```
   若 bootloader 不接受该 96 MiB 镜像，再退回到“备份原 `boot_b` 后只刷 `boot_b`”的方式；不要动 `boot_a`、GPT、分区或数据卷。
2. 观察/记录：
   - 控制中心是否出现手电按钮；点击是否点亮；关闭是否熄灭；30 s 是否自动熄灭。
   - 日志查找 `torch: the light is iOS's (/dev/annibale-torch)`、`annibale: cameracaptured: the kernel has a flashlight (/dev/annibale-torch)`、`torch: channel 0 is lit at … mA`。
   - 亮度滑块从最低到最高拖动，确认屏幕实际变化；`bl_trace=1` 下记录 `MiniAppleARMBacklight` / `dcs: write … 51 …` 的 DBV 范围。
3. A 通过后试 B（`fastboot boot candidate-B.img`），对照最低/最高/中间档观感与 DCS 写入值，确认 K80 校准后的范围。
4. A/B 任一出现挂起/无法启动：长按电源约 10 s 重启/进 fastboot；`fastboot boot` 测试不会改原 `boot_b`；若曾刷过 `boot_b`，刷回原持久镜像即可，数据分区不受影响。
5. 确认后再去掉诊断用 `bl_trace=1`，生成定稿 payload 与 boot 镜像，才写持久 `boot_b`。

## 6. 后续待办

- 真机验证 A/B；记录 channel 0 手电亮度与 3 档亮度观感。
- 若手电偏暗：确认 channel 0/1 是否为同一颗/双路 LED 后，再准备双通道（各 ≤125 mA）候选。
- 若亮度曲线不顺：按实测三档调整 nits 映射；确认重启亮度持久化。
- 触觉反馈（`annibale_haptic`）未在本次范围内，可另行准备。
