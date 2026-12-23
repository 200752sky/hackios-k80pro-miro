# 2026-12-23 · miro 完整启动镜像临时启动

已在一台已部署双系统的 K80 Pro 上通过 Android bootloader 的 fastboot boot 临时启动到桌面。测试未刷分区，未切换活动槽。结束后重新加载之前的 iris14 临时载荷，确认 SpringBoard、backboardd、cameracaptured 运行。

## 验证范围

- 使用 [自动提取工具](../tools/uefi_inputs.py) 从 K90full 名称的 **miro** 历史启动包取出 loader、UFS 驱动和 DTB。三份输入分别与 rot23 包和原 FD 对照一致。重新编译 FD 后再次提取，内容仍相同。单独提供一个 EFI 文件的负例未生成输出目录。
- Linux 上使用预备好的 Mu 缓存重建 FD。M1 在独立目录重新编译 XNU、libannibale-media.dylib、libannibalemetal.dylib 和 AnnibaleMetal。复用已准备的 SDK 和依赖。
- 以 rot23 的启动参数、rdimage 与外壳为基础，在 rot22 根盘替换三个用户态组件，再封装 XNUP 与 96 MiB boot，AVB 哈希检查通过。沿用设备既有系统和数据卷，未验证首次安装、全新系统卷或全部用户态从零部署。

| 产物 | SHA-256 |
| --- | --- |
| miro.fd | `b0c0fa427b607b5c055000f02ba84f65ec4174de900cbc4e78ef1e8d93e37d18` |
| kernel.macho | `7f9680021a01278f11692f1d9f8432478a59de18116d36ab71f9b7877351d7ca` |
| standalone.xnup | `a553190da9ef898cf5d0a7b8a0ef7989cfe822aa3400c889c01fd5a17e85024b` |
| boot.img | `b26e20d2519b348a53d59bde773bf5204114092b08f4c57e7c0bf35654f45089` |

## 设备观察

loader dual02 读取内嵌载荷。日志记录内核长度 0x1959540，与本次产物一致。两次进程采样中 SpringBoard、backboardd、cameracaptured 的 PID 未变，屏幕确认到达桌面。

从 modem_a 加载 ADSP DTB 和主固件，扬声器及播放服务启动命令返回成功。日志同时出现 12 MiB 低地址内存分配失败和一次 GPR 等待超时。尚未验证实际音质、相机录像、长时间稳定性或双系统切换。
