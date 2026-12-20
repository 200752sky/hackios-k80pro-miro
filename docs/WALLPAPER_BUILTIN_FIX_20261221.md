# 系统自带壁纸加载失败的修复与真机验证（2026-12-21）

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
