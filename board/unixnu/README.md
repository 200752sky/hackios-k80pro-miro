# unixnu 启动器集成（iOS 26 并存，iOS 17 不动）

## 1. 新增 OS profile
1. mkdir -p UniXNU/profiles/os/ios-26.6.2-23G90
2. 把 profile.toml.template 复制为 profile.toml，按 K90 的 docs/development.md 与 iPhone18,3 26.6.2 的 BuildManifest 填 TBD。
3. configs/ios26.config：从 ipados.config 复制并按 26.6.2 契约调整（参考 K90 的 xnu26 配置）。
4. patches/：迁移期先留空，由 K90 树的补丁充当。

## 2. 新增设备条目
- 把 device-entry.toml 追加到 UniXNU/devices.toml。
- 原有 iOS 17 的 miro 条目（os_profile = ipados-17.7.11-21H461）保持不变，启动器并列显示两个目标。

## 3. 构建与打包
- iOS 26 目标使用 K90 的 xnu26/build-macos.sh 产出内核，再用 xnuloader/mkpayload.py 组 payload；
  unixnu 侧只新增构建入口，不修改 iOS 17 的 unixnu kernel 流程。
- 输出目录建议：out/miro/ios-26.6.2-23G90/miro/，与 iOS 17 的 out/miro/ipados-17.7.11-21H461/ 并列。

## 4. 验收
- unixnu 启动器列出两个目标：miro / iOS 17、miro / iOS 26。
- 选择 iOS 26 时走 K90 树构建产物；选择 iOS 17 行为与今天完全一致（回归基线）。