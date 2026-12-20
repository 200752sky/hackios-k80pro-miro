# 当前状态 2026-12-17 — 浏览器 B站网页修复

在 2026-12-16 基线（payload-ftsmulti）与最新音频版（payload-volprobe）之上，
本轮修复 Safari/WebKit 播放 B 站网页视频的两个驱动侧问题，并固化为新基线：

- **新基线 payload**：`本机路径`（52,986,904 B，sha256 `cbbe96a88981abc8d8223b9ef0bfc21d322b719cc3a5f1007bf7dbf1361bec5f`）
- 组件：kernel/cmdline 同 `payload-volprobe`（`74d1de2d…` / `511c0fb7…`）；ramdisk = `root-test-mf2.apfs`（`b2fd1e7e…`）
- 修复：
  1. metal 库（`annibaledrawable.m`）：支持 `v0a8`（420YpCbCr8VideoRange_8A_TriPlanar，3 平面）IOSurface；
     保持 alignment=64（不得用 align32，V3 曾致 SpringBoard 重启循环）；
  2. `metal 修复库`：`setOwnerWithIdentity:` no-op 返回 `KERN_SUCCESS`（`i@:I`），修 ANGLE `rx::mtl::setOwnerWithIdentity` 崩溃；
  3. metalfix 持久化：root `etc/inject.conf`（开机自动注入 WebKit.GPU/WebContent）。
- 驱动 sha：`metal 库` 444,864 B `62266ac9…`；`AnnibaleMetal` 444,848 B `a3af3b29…`；`metal 修复库` 50,144 B `4e6f3733…`。
- 验证：boot tag y17f1（BT connected），用户确认 Safari B站网页可以播放。
- 残留：仍见 `422f`（4:2:2 2-plane, Metal format 502）不支持的 Failed to allocate 日志（145 次）；可后续支持。
- 详细报告：`本机路径`；归档 `本机路径`；handoff §14.247。
