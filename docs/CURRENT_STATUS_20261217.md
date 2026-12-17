# 当前状态 2026-12-17 — 浏览器 B站网页修复

在 2026-12-16 基线（iter392bx-ftsmulti）与最新音频版（iter392cl-volprobe）之上，
本轮修复 Safari/WebKit 播放 B 站网页视频的两个驱动侧问题，并固化为新基线：

- **新基线 payload**：`G:\ios26\work\wifi-work\iter392co-mf2.bin`（52,986,904 B，sha256 `cbbe96a88981abc8d8223b9ef0bfc21d322b719cc3a5f1007bf7dbf1361bec5f`）
- 组件：kernel/cmdline 同 `iter392cl-volprobe`（`74d1de2d…` / `511c0fb7…`）；ramdisk = `root-p4-bt14-mf2.apfs`（`b2fd1e7e…`）
- 修复：
  1. `libannibalemetal`（`annibaledrawable.m`）：支持 `v0a8`（420YpCbCr8VideoRange_8A_TriPlanar，3 平面）IOSurface；
     保持 alignment=64（不得用 align32，V3 曾致 SpringBoard 重启循环）；
  2. `libannibale-metalfix.dylib`：`setOwnerWithIdentity:` no-op 返回 `KERN_SUCCESS`（`i@:I`），修 ANGLE `rx::mtl::setOwnerWithIdentity` 崩溃；
  3. metalfix 持久化：root `etc/inject.conf`（开机自动注入 WebKit.GPU/WebContent）。
- 驱动 sha：`libannibalemetal.dylib` 444,864 B `62266ac9…`；`AnnibaleMetal` 444,848 B `a3af3b29…`；`libannibale-metalfix.dylib` 50,144 B `4e6f3733…`。
- 验证：boot tag y17f1（BT connected），用户确认 Safari B站网页可以播放。
- 残留：仍见 `422f`（4:2:2 2-plane, Metal format 502）不支持的 Failed to allocate 日志（145 次）；可后续支持。
- 详细报告：`G:\ios26\work\browser-bilibili-fix-2026-12-17.md`；归档 `G:\ios26\work\browser-fix-20261217\`；handoff §14.247。
