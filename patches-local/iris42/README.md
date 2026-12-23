# iris42 相机、录像与麦克风源码记录

2026-12-23 的 REDMI K80 Pro（miro）实机验收以 iris42 为基线。这里收录从 M1 构建树导出的内核与用户态相关源码。iris42 启动包使用 iris41 内核。现有 BUILD.md 仍适用于仓库已记录的通用构建路线。此目录是增量源码快照，尚未验证从干净工作树重现 iris42 完整镜像。

## 实机结果

| 功能 | 验证情况 |
| --- | --- |
| WCD9395 麦克风 | iris31 测试录像包含 270 个 20 ms 音频块，全部有效。模拟增益 24 dB，采集队列 8 槽，40 ms 抖动缓冲 |
| 后摄 | ISP 降低测光和锐度采样开销后，预览最高约 60 fps，实测录像约 28–30 fps |
| 前摄 | OV20B40 mode 2 提供 2592×1458、30 fps。点对焦闪屏及成片方向已修复。交接记录显示 iris42 实拍成片画质验收通过 |
| 相机界面 | 恢复原生相机图标。状态栏新增实时帧率显示，可通过 /private/var/tmp/annibale_fps_off 关闭 |

前摄用 group 3 提交曝光与增益。OV20B40 曝光寄存器按整数行写入，去掉多余的左移。预览和成片曾使用不同的色调路径，成片路径中移除了强制高光去色和 1.5 倍拉伸，并加入轻度色度和亮度降噪。Framebuffer 扩展了预览行数上限，保留旧静态缓存，并为较高的预览画面动态分配空间。

## 源码与本地输入

- kernel/xnu/files 收录相机模式、曝光、Framebuffer、麦克风及 Iris AVC 相关驱动。
- userland/src 收录相机设备、ISP、Camera AVC、VideoToolbox 和状态栏相关源码。
- iris42 根盘沿用兼容旧根盘的前摄表文件名 camera-ov20b-front-mode4.tab，实际内容为 **mode 2**。使用通用固件工具时仍应遵循该工具的模式表校验规则。
- 下表是本地归档产物的校验值。构建还依赖该设备对应的固件、模式表、旧根盘的其余组件，以及与内核匹配的用户态库。本次同步未重新编译或进行新一轮实机测试。

| 本地归档产物 | SHA-256 |
| --- | --- |
| boot-ios-dual-iris42.img | a9fe5deee9eb812b1f6bf6359e6fb4a9472babab59acfe119e7ba73c4442a8c7 |
| K80Pro-standalone-iris42.bin | f8b7410a6936818f339cc1a8aee97e42601fc4194787cd6773fdbd217cc78643 |
| kernel-iris41.macho | d44e6d84a2fc076709191e42ef6ab517e1d83f92f3dfc6341870c451d6274473 |
| libannibale-media.dylib | cfc2e18685e281a04c0751c1b9100185a06503374b67afd05829209664acab20 |
| libannibale-statusbar.dylib | af4f626f05997c23e0a292bff820f3252324b0145677e1229655e881ae63c20b |
| camera-ov20b-front-mode4.tab | 801e0cba56cc84a8d5fe55ae13cd21fc9ee23a946199c8520681f79ad88cadde |
