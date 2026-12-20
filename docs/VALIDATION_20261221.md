# 上机验证记录 2026-12-21 — K90 通用优化候选 C（含手电/亮度候选 B）

> 2026-12-21 后续：fix6 全局纹理放宽导致 GPU 分配耗尽与崩溃循环后已回滚；随后 fix7/fix8 将改动收窄为 IOSurface-only 并限制 mobileassetd 开机只启动一次，设备当前运行 fix8，内置壁纸画廊/动态编辑器通过 8 分钟压力观察。见 [WALLPAPER_BUILTIN_FIX_20261221.md](WALLPAPER_BUILTIN_FIX_20261221.md) §5。

真机为 REDMI K80 Pro，已通过 `fastboot flash boot_b` 刷入候选 C（96 MiB 候选 boot 镜像，内核 SHA-256 `666d25b8…`，root `1c8a17c9…`），完成一组交互测试；当前设备仍运行候选 C。原回滚镜像 SHA-256 `e6df0bef…`。

## 结果总览

| 项目 | 结论 | 实测证据 |
|---|---|---|
| 手电筒按钮与驱动 | ✅ 通过 | 控制中心出现手电筒按钮；点击后 `/dev/annibale-torch` 读回 `LIT at 500 of 1000`，再点读回 `dark, 0 of 1000`。独立 `AVFlashlight` 探针报告 `hasFlashlight YES`、`available YES`、`level 0.50` 成功、内核 lit 500，off 后 dark 0；驱动日志确认 K80 125 mA 上限与 `/dev/annibale-torch`。 |
| 亮度滑块与 K80 范围 | ✅ 通过 | 启动日志：`MiniAppleARMBacklight: brightness 15 to 5460`；拖到最低面板回读 15（0x0f），拖到最高回读 5460（0x1554），DCS 0x51 写值/读回一致；中间值约 2248。正常重启后启动日志显示 `start 2248`，面板首写 `51 08 c8`，NVRAM 保留用户亮度。 |
| EDR 桌面/应用亮度跳变 | ✅ 驱动/配置侧通过 | 新 root 的 `/var/preferences/com.apple.libEDR.plist` 经 `/etc/var.skel` 复制到数据卷 `/private/var/preferences/`，内容与预期一致，重启后仍在；启用 `bl_trace=1` 时打开 PiliPlus、Photos 等应用，背光日志未出现 EDR 1.2× 亮度请求（仅启动/滑块请求）。视觉舒适度仍建议用户主观确认。 |
| PiliPlus / OpenGL ES | ✅ 通过 | `trollstorehelper open com.rayc.cilicili` 成功；主界面完整渲染（文字/图标/封面正常），点开视频进入播放界面并显示连续视频帧，进程存活；回桌面后未见崩溃/重启。 |
| 普通重启 / 卸载 `/dev` | ✅ 通过 | 从 iOS 用户态调用 Mach reboot（正常重启）后返回 loader 重新加载同一候选 C；新启动日志完整，无 panic；数据卷、EDR plist、亮度 2248 均保留。 |
| 电池 42/45 °C 两级限频 | 🟡 仅编译/运行冒烟 | 新内核已加载、运行中未见异常/误限频；实测电池温度约 38.5 °C（未达到 42 °C 阈值），未触发电池限频日志，因此 42/45 °C 动作本身尚未在真机实测。 |
| Wi-Fi 连接时扫描队列修复 | 🟡 已应用、未做压力复现 | 正常启动自动连接已有 5G 网络，日志见 WMI 扫描事件与 ASSOCIATE/join 完成；未复现连接期间设置页排队扫描压力场景。 |
| 照片设为壁纸（G41） | ❌ 部分通过，未能完整应用 | 编辑器不再崩溃：约 15–20 秒后完成准备并渲染照片/锁屏预览，可操作；但点「添加」后失败，提示「无法保存墙纸，稍后再试」；换照片重试出现「载入空间场景失败：无法下载模型，请检查网络连接并重试」。CrashReporter 未见新崩溃报告，但未能完成上墙/主屏显示照片。 |

## 关键原始日志/产物（本机验证目录，不纳入仓库）

- 候选 C 启动/运行时日志、亮度拖到上下限日志、重启前后日志：保留在本机验证目录，不纳入仓库。
- 启动时背光日志：`MiniAppleARMBacklight: brightness 15 to 5460, 5 to 400 nits, start 1596 (98.220 nits)`（新范围生效）；重启后 `start 2248 (167.007 nits)`，DCS `51 08 c8`。
- 亮度范围端点：最低 `DCS read 52 -> 15` / `write 51 00 0f`；最高 `DCS read 52 -> 5460` / `write 51 15 54`（0x1554）。
- 控制中心截图、PiliPlus 主界面/播放界面截图、照片编辑器预览截图、壁纸保存失败弹窗截图已保存在验证目录。
- A/B/C 文件与 SHA-256：见候选 C 的 `manifest.json`；当前设备 `boot_b` = 候选 C（`bl_trace=1` 诊断参数仍在）。

## 后续动作

1. **壁纸保存未闭环**：排查「无法保存墙纸」；尝试非空间/普通照片或关闭空间场景后重试；若仍失败，检查 K90 v0.3.3 其余用户态库/PosterBoard/PhotosPosterProvider 依赖是否需同步（本轮仅替换 EDR、AIR、重建 Metal 库并打内核/驱动补丁）。
2. 电池温控：在安全前提下充电/负载升温到 42/45 °C，观察 `cpufreq: battery … thermal cap state` 与频率降档及冷却恢复。
3. Wi-Fi：连接过程中反复进入设置页触发排队扫描，确认无丢失。
4. 以上确认后去掉 `bl_trace=1`，制作最终持久镜像；当前若需退出候选 C，可刷回原持久镜像（SHA-256 `e6df0bef…`），数据分区不受影响。
