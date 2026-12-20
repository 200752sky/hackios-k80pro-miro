# 系统自带壁纸加载：修复尝试、短时通过、稳定性回退与回滚（2026-12-21）

> **当前状态（02:56 更新）：fix8 已通过 8 分钟动态壁纸压力观察，正在设备上运行。** 修复把 Metal 改动收窄到仅 IOSurface 导入路径，并把 mobileassetd 改为仅在开机 RunAtLoad 启动一次；fix6 的 GPU 耗尽与 backboardd/SpringBoard 崩溃循环不再出现。详见 §5。

真机为 REDMI K80 Pro 上的 iOS 26.6.2（23G90）环境。修复前「设置 → 墙纸 → 添加新墙纸」黑屏；原稳定镜像同样复现，属于已有缺口而非候选 C 引入。修复后壁纸画廊全部缩略图正常显示，点击内置「iOS 26」壁纸能进入完整预览编辑器。

## 1. 两个根因与修复

### 1.1 Metal 纹理用途校验使壁纸预览 draw 失败

- 日志：`the draw failed: downsample_4_frag_lph samples texture 3 and that texture was made without MTLTextureUsageShaderRead`。
- `libannibaleair` 严格校验采样纹理必须具备 ShaderRead；而 K80 驱动 `annibalemetal_texture.inc` / `annibalemetal_device.inc` 直接用描述符的 usage，CoreAnimation/PosterBoard 的普通颜色渲染目标（如 `MTLTextureUsageRenderTarget=0x4`）随后被用作着色器输入时被 AIR 拒绝。
- 修复（K80 `tools/userland-driver`）：创建纹理时，对普通颜色格式（`pixel_format < 250`）且 usage 含 `MTLTextureUsageRenderTarget` 的描述符补上 `MTLTextureUsageShaderRead`；覆盖常规、IOSurface 与 buffer 纹理创建路径。实际补丁见 `patches-local/current-20261221/wallpaper-fix/`。
- 重编 `libannibalemetal.dylib` 与 `AnnibaleMetal`（arm64e，ad-hoc 签名）。
- 仅此步后 draw 错误、4099 及壁纸画廊仍失败，说明还有第二个缺口。

### 1.2 launchd 任务缓存缺少 Proactive 与 MobileAsset 守护进程

- 日志：`NSLocalizedFailureReason = "Fetch from gallery service failed"`，其下为 `NSCocoaErrorDomain 4099`；`PBFProactivePosterGalleryLayoutProvider` 调用的 `ATXFaceSuggestionClient` 经 `com.apple.duetexpertd.atx` / Proactive FaceSuggestions 服务取画廊配置，但 K80 自定义 launchd 缓存没有 `com.apple.duetexpertd` 任务，守护进程从未运行。
- 手工/重启拉起后 `duetexpertd` 立即 SIGTRAP：`Failed to initialize datavault for DuetExpertCenterAsset`（`ATXEnableMobileAssetDataVault`）；同一缓存也缺少 `com.apple.mobileassetd` 任务，数据保险库未初始化。
- 修复：从 iOS 26.6.2 原系统卷的 `/System/Library/LaunchDaemons/com.apple.duetexpertd.plist` 与 `com.apple.mobileassetd.plist` 读取标准 job 定义，加入 `/xpc/launchd.plist` 的 `LaunchDaemons` 缓存，重新打包 root APFS。至此前两项守护进程正常启动，壁纸画廊服务恢复。

## 2. 真机验证（修复候选 fix6）

- **进程**：`mobileassetd`（root）、`duetexpertd`（mobile）持续运行；`PosterBoard` / `SpringBoard` 正常。
- **壁纸画廊**：打开「添加新墙纸」，顶部照片/照片随机显示/表情符号/颜色等入口与「精选」缩略图全部加载完成，包括「iOS 26」「团结之韵」「收藏」「天文」「颜色」「表情符号」。
- **内置壁纸编辑**：点击「iOS 26」进入动态壁纸预览编辑器，蓝绿曲线、时钟、动态/变体切换与添加小组件界面均正常绘制。
- **日志**：无 `the draw failed`、无 `Fetch from gallery service failed`、无 `NSCocoaErrorDomain 4099`、无 `Gallery options not found` / `Rendering configuration not found`、无 SMMU fault 或 panic；CrashReporter 无新报告。
- **原有项冒烟**：EDR plist、手电/亮度候选保持；普通重启通过（此前候选 C 验证）。
- **未闭环**：从「照片」选图设为墙纸在编辑器可渲染，但点「添加」仍报「无法保存墙纸，稍后再试」；此项与系统内置壁纸画廊加载是两个问题，仍需排查。

## 3. 当前产物与哈希（本机验证目录，不纳入仓库）

- 修复启动镜像（已写入 `boot_b`，当前设备运行）：SHA-256 `9169a944b59789187430f34789700487e1ee130f661686598a183bde9e0f3a16`，100,663,296 B。
- root APFS（25,165,824 B）：SHA-256 `f8b4fd151b20c15b4c8a3665b9f56298a793a5efb05e4d652a05f6c3b6fddaf9`。
- standalone payload（55,836,464 B）：SHA-256 `20e825b273ade73b56ab6da8099ca82ddf64df5e383f6f606f43b952db6d5976`。
- `libannibalemetal.dylib`：`e6a9ab573850f235c052301af08120d418183de320d4ecb3b87d8cdd1bb3d68b`；`AnnibaleMetal`：`fa6c1513c5aff0001415c8fee5373175a0434668c762d60b7747bbde2a266b31`。
- 原稳定回滚镜像 SHA-256 仍为 `e6df0bef35633cd3518a8bb027e8c0e3f83ce70ae53e3475d197d2c98aed3142`，未改动。
- 当前修复版仍保留 `bl_trace=1` 以及每条纹理创建最多 40 行的 `texture descriptor:` 调试输出；定稿时可去掉。


## 4. 稳定性回归与回滚（2026-12-21 02:18–02:23）

- fix6 启动并完成内置画廊/编辑器验证后约 4–5 分钟，系统卡在桌面白图标、SpringBoard 不存在并反复重启。
- 内核控制台：`MESA: error: flush_submit_list:157: submit failed: -6 (Device not configured)`；`annibalemetal[backboardd]: Mesa would not allocate … After a few dozen allocations in one boot this driver starts refusing outright`；随后 backboardd 大量 `a drawable's texture needs the compiler library`、`Failed to allocate [1206 x 2622] BGRA framebuffer`。
- CrashReporter 新报告：`backboardd-2026-12-21-021947.ips` 在 `libannibaleair fd_submit_sp_destroy → fd_submit_del → cleanup_submit → fd_batch_flush → rwa_flush → -[AnnibaleMetalCommandBuffer commit]` 中 abort；`iconservicesagent-…-021955.ips` 在 `RenderBox RB::Device::make_index_buffer` precondition failure；`SpringBoard-…-022116.ips` `EXC_BAD_ACCESS` 于 `SUICOrbView _createSphereBuffer`；另有 mobileassetd 报告。
- 处置：通过 loader `oem stop` → `fastboot flash boot_b` 回滚到原稳定镜像（SHA-256 `e6df0bef…`）→ `reboot`。回滚后 SpringBoard/backboardd/iconservicesagent 持续正常，无新崩溃报告，已唤醒解锁到桌面。
- 结论：画廊加载修复思路部分有效，但当前 fix6 的 Metal 纹理用途放宽或新增守护进程的资源影响会耗尽 GPU 分配并拖垮图形服务；不能在每日使用镜像中保留。后续需把纹理用途修补限制到具体崩溃纹理/着色器组合，或单独隔离两个 launchd 任务的内存/GPU 影响；未验证前保持原稳定镜像。


## 5. 稳定性修复：fix7 → fix8（2026-12-21 02:23–02:56）

### 5.1 收窄 Metal 改动（fix7）

- 撤销了 `annibalemetal_device.inc` 常规 `newTextureWithDescriptor:` 路径及 buffer 纹理路径的 RenderTarget→ShaderRead 放宽，恢复其原始逻辑；只保留 `annibalemetal_texture.inc` 的 `newTextureWithDescriptor:iosurface:plane:` 导入路径，对 `pixel_format < 250` 且 usage 含 RenderTarget 的 IOSurface 描述符补 ShaderRead。
- 原因：PosterBoard/CA 采样的是 IOSurface 导入的渲染目标；普通驱动渲染目标（内置动态壁纸、窗口合成大量使用）不需要额外 sampler binding。fix6 的全局放宽使这些纹理多出一种用途，极可能触发了每进程 GPU 分配池早点耗尽（观察到 `fd bo new failed`、`Mesa would not allocate`、`submit failed: -6`、最终 backboardd `fd_submit_sp_destroy` abort）。
- fix7 重编的稳定版 Metal 二进制：`AnnibaleMetal` `a464e794…`、`libannibalemetal.dylib` `6f1f8e2c…`；安全补丁见 `patches-local/current-20261221/wallpaper-fix/k80-wallpaper-metal-usage-safe.patch`（旧的全局版本仅作回滚历史保留，不建议使用）。
- fix7 实测：内置画廊全部缩略图与 iOS 26 编辑器正常；核心进程 SpringBoard/backboardd/duetexpertd 在 6.5 分钟内稳定，无 GPU 分配/提交错误。但发现 `mobileassetd` 约每 1–2 分钟启动一次并在 `libimage4` 安全个性化处 SIGTRAP（LaunchEvents 周期触发）；不影响核心图形，但属于后台崩溃循环。

### 5.2 限制 mobileassetd 启动次数（fix8，当前运行）

- 缓存中的 `com.apple.mobileassetd` 任务去掉原系统 plist 的周期 `LaunchEvents`，仅加 `RunAtLoad: True` 保留开机一次启动；`duetexpertd` 任务保持恢复。
- 该修改仍让 MobileAsset 数据保险库在开机时完成初始化，duetexpertd 持续运行；`mobileassetd` 在安全个性化处仍会产生一条 boot 期报告（约 02:48:04），但不再周期重启。
- fix8 校验：开机后先确认内置画廊成功；打开 iOS 26 动态壁纸编辑器并保持约 8 分钟，同时每 30 秒检查进程。SpringBoard PID 29、backboardd PID 39、duetexpertd PID 175 全程不变；PosterBoard、Preferences、MusicWidgets 正常运行。`mobileassetd` 仅在监控约 t+61s 观测到一次（PID 422），之后不再出现。
- 日志：8 分钟内无 `fd bo new failed`、无 `submit failed`、无 `would not allocate`、无 `Failed to allocate`、无 `the draw failed`、无 gallery/4099、无 SMMU fault/panic、无 `the compiler library there is no GPU`。监控时间窗口之后仅见 `mobileassetd-…-024804.ips` 一条后台报告；核心进程无崩溃。
- 结论：内置壁纸加载与动态壁纸预览在当前 fix8 可用并已通过 8 分钟压力观察；仍需注意每次开机有一条 `mobileassetd`（MobileAsset 安全个性化不受支持）后台报告，后续可评估完全移除该任务/仅在需要时初始化。照片从相册「设为墙纸 → 添加」保存失败仍是独立未解决问题。

### 5.3 fix8 产物

- 启动镜像（已写入 `boot_b`，当前运行）：SHA-256 `039b4ddf1b117d81c83defa244e5af5b61bbee0fc82c8909a1688cdaeb263235`，100,663,296 B。
- root APFS：SHA-256 `96eee23934d2f88302d75c44ed4b70dd0225bdff461517ad0d827b6ef51f736c`，25,165,824 B。
- standalone payload：SHA-256 `2d6c492059eeec59ffc0631248dfc922b442369ef94d7f691bcf8808117d5244`，55,836,464 B。
- 原稳定回滚镜像 `e6df0bef…` 未改动；若 fix8 在更长使用中出现异常，可回滚。


## ⚠ 后续稳定性回退（2026-12-21 04:24）

fix8 + k90full 连续使用约 39 分钟后 GPU BO 分配耗尽：`fd bo new failed` 1536 次、`Mesa would not allocate` 280 次、`submit failed -6`，backboardd ABA（崩溃报告 042447）后无法重新打开 GPU，SpringBoard 循环重启，系统卡在照片墙纸编辑器/App 切换界面。8 分钟压力观察不足以证明长期稳定；该组合不能作为日常镜像。已回滚原稳定镜像并正常启动。
