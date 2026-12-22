# 2026-12-22 miro 源码候选

以实机回退组合 rot23 内核和 rot22 根盘为对照。这里的源码经过独立构建，仍需实机验证。请按 [BUILD.md](../../BUILD.md) 准备，避免手工重复套用同一补丁。

- `miro-overlay.patch` 在 12 月 16 和 18 日覆盖层上增补 28 个文件，涉及 GPU、显示、相机、蓝牙、APFS、温控与手电筒。
- `rot23-timebase.patch` 和 `boot-defaults.patch` 应用于已生成的 XNU 源码树。前者保留缩放时间基机制并允许用户态读取虚拟计数器，后者接入已有的板级默认参数表。
- `kernel/tools/userland-driver` 为 Metal 源码覆盖层。三个后续实验修改过的文件选用实验前副本。`userland/src` 收录摄像头、ISP 与媒体代码，媒体源取自 stop1 诊断前的备份。未引入后续录像限帧、降采样、Iris 编码和 HDR 试验。上游及第三方代码沿用原许可。
- 旧快照的覆盖顺序已写入 [prepare.py](../../tools/prepare.py)。M1 编译使用现有 SDK 依赖和缓存的 Wi-Fi 源码，Metal 编译存在警告。未从当前开发树整体复制或发布固件。

| 文件 | SHA-256 |
| --- | --- |
| 原版 rot23 内核 | `502df1352c3e8d6657db99b7f0a4b58cd93811ccaa3c0e3ab1e55887879dac65` |
| 原版 rot22 根盘 | `325f24b92786a6e60192f9e320db51f1434d202e37fefa22e00ed82c0f114405` |
| 原版 XNUP 和重建对照 | `73382f829f648d80f1f17e196b8d6836e590a037b8d13fe3b9a26f6108ce8d61` |
| 原版 boot 和重建对照 | `560816d334058c93d625d6327185122a1c87d75aede2c1c0d5673a54baef25ee` |
| 本次编译内核 | `d1f6cb431eace02750c903ee019cd71b86146d6e96ac038142409ade0b4cc988` |
| 本次编译内核及三个组件替换后 boot | `56f25371d33029c9454c69ad98c9f3182877473d48825e0fa8419ccf9528c8c8` |

候选制品会受编译环境、签名和 APFS 元数据影响。只有原版组件的拆装测试获得逐字节一致的结果。
