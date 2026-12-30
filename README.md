# REDMI K80 Pro（`miro`）运行 iOS 26 · 实验性移植仓库

[iris42 相机与麦克风验收及源码](patches-local/iris42/README.md)

[miro2 UEFI 工程](board/uefi/README.md) · [ADSP 音频固件提取](docs/FIRMWARE.md#adsp-音频固件)

[本机固件提取、相机模式表生成与根盘集成](docs/FIRMWARE.md)

[2026-12-30 `payfix-v2` / `prompt-v2` 原生 `arm64e` CI 构建与上机验证](docs/PAYFIX_V2_CI_20261230.md)

本仓库记录在 REDMI K80 Pro（SM8750）上运行 HackiOS 的板级适配、补丁、验证与已知限制。当前为实验版本，仅源码、补丁和文档，不分发 iOS 系统文件或厂商固件。

## 构建与恢复

[源码、APFS 与启动包构建](BUILD.md) · [安装、备份、双系统与恢复](INSTALL.md) · [12 月 22 日源码与验证范围](patches-local/current-20261222/README.md)

已验证原版启动包拆装后逐字节一致。[重编 UEFI、内核与媒体组件已通过临时启动到桌面验收](docs/BOOT_CHECK_20261223.md)。首次分区安装尚未验证；**源码级 System 卷（`system26.apfs`）已实测从 23G90 原始镜像经 `fetch → stage` 生成通过**，见 [BUILD.md](BUILD.md)；候选镜像尚未实机启动。

## 让 AI Agent 引导

如果习惯使用 AI 编程助手，可直接发送下面这一行：

```text
请先阅读 https://github.com/fangliyan473-svg/hackios-redmi-k80Pro-miro 中的 README.md 和 docs/CURRENT_STATUS_20261220.md，先确认目标机型、电脑系统、已有合法材料和最小目标，只读检查设备并提醒备份后，按里程碑引导我推进；写入前先等我确认。
```

[root.apfs 根盘工具与使用说明](docs/ROOT_APFS.md)涵盖从本机启动镜像提取、校验、重建根盘和替换 XNUP 中的 ramdisk。

## 支持状态

✅ 可用　🟡 部分/实验中　❌ 未实现

| 状态 | 项目 | 说明 |
|---|---|---|
| ✅ | 系统与基础界面 | iOS 26.6.2 可启动到锁屏/桌面，设置与常用应用可用 |
| ✅ | 应用安装 | TrollStore 可安装解密后的 IPA |
| ✅ | 存储与双系统 | APFS 数据卷、持久化启动菜单、Android 用户数据保留 |
| ✅ | Wi‑Fi | 2.4G/5G 扫描、自动连接、重启重连 |
| ✅ | 触摸、扬声器与按键 | 触控、扬声器、音量调节、自动锁屏可用 |
| 🟡 | 相机 | iris42 实测后摄预览最高约 60 fps、录像约 28–30 fps。前摄 2592×1458 模式、点对焦和成片方向已验证 |
| 🟡 | 蓝牙与音频 | WCD9395 麦克风录音已实测。蓝牙固件下载仍偶发卡住，A2DP 音质仍受限 |
| 🟡 | 图形与性能 | Metal、120 Hz 输出与 PiliPlus 视频可用；3D 游戏功耗/帧率与横屏叠加层仍待优化 |
| 🟡 | 3D 游戏 | 《崩坏3》可下载资源、登录并进入主页；已修复登录后 compute 崩溃与横屏旋转；仍有闪屏、按钮延迟，长时间运行偶发音频停止 |
| 🟡 | 电池与温控 | CPU/GPU 传感器限档与满频策略已适配；充电时电池约 42 °C 会锁定性能档，长时间高负载未验收 |
| 🟡 | 复杂安装负载 | 大体积 IPA 安装时仍可能触发 GPU 资源保留耗尽，尚不能作为稳定使用场景 |
| 🟡 | 壁纸 | 内置壁纸画廊和动态预览可用，长时间稳定性有限；照片设为墙纸保存仍失败 |
| ✅ | 手电筒与亮度 | 手电档位与亮度调节可用，重启后保留亮度 |
| ❌ | 未实现 | 蜂窝/5G、定位、隔空投送、屏幕镜像、CarPlay 等 |

## 当前状态摘要

- 系统已进入可用阶段，但游戏、蓝牙、音频和复杂安装负载仍有未闭环问题。
- 最新验证与限制记录见 [docs/](docs/)；源码补丁见 [patches-local/](patches-local/)，常规工具脚本见 [scripts/](scripts/)（仅使用 `BUILD.md` 列出的入口），历史实验脚本归档在 [scripts/legacy/](scripts/legacy/)（含旧电脑绝对路径，仅供查阅）。
- 刷机或写入分区前请完整备份，风险自负。

## 许可与致谢

原创脚本、补丁与文档采用 MIT 许可；第三方内容沿用各自许可。感谢 HackiOS 社区及 UEFI、内核、用户态和图形工具上游作者。本项目与 Apple、Xiaomi/REDMI、Qualcomm 无关。
