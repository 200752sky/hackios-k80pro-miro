# miro iOS26 内核 bring-up — 2026-12-03 深夜进展（续）

## 今晚达成
1. 内核从“上电即 PAC 崩”推进到 **bsd_init / root 挂载阶段**（稳定、可重复）：
   - 固件 DarwinBoot ApplyFixups 直通（源码级）→ XNU 自己完成 192,047 个 fixup 签名；
   - 源码版 corecrypto 替代原版 kext；OSKext/trustcache 各关通过；
   - EL1 PAC 关闭（SCTLR_PAC_KEYS_DEFAULT=0）；未映射函数 stub 改为返回 0；
   - 屏幕内置冻结诊断页（root step / ufs ready / blk reads / srcstor marker 等）。
2. **23F84 原始 root 镜像管线全程打通**：
   - Apple CDN 断流后自写可续传下载器；Linux 上 AEA 解密（liblzfse + HPKE）成功；
   - 生成 vroot 块校验表并与内核内置签名策略逐项校验通过；
   - 产出 userland root 镜像 = 14,088,667,136 B（13.12 GiB），已通过 `fastboot flash unixnu` 写入专用分区（Android 未动）。
3. 定位并修复 source storage 启动路径两个问题：
   - `native_source_storage_start()` 原来在 vfsinit 后调用会**死锁**在 OSKextLoadKextWithIdentifier；已移到 setconf() 前（补丁已存 patches-local/）；
   - `ml_unsafe_kernel_text()` 断言因 ADT 缺少 iBoot 属性而触发；已放宽（补丁已存）。
4. 当前新崩溃：强制加载 Apple IOStorageFamily kext 时，崩溃点位于 **IOStorageFamily kext 代码内**（pc 0xfffffff009fa2044，data abort，x0=0）。
   说明强制 kext 启动时序/前置状态仍不满足；需要改为“等正常 kext 启动流程把 IOStorageFamily/APFS 起来后，再延迟注册我们的块设备”，
   或让 IOStorageFamily 在系统正常的 kext 启动阶段加载。

## 关键文件
- 最新镜像：本机路径（内核 sha 5f7debc7…）
- 已刷 unixnu：本机路径（13.12 GiB，窗口哈希与策略匹配）
- 本机补丁：本机补丁快照目录
- 23G90 换装包：本机 iOS 系统镜像换装工具目录
- 内核工作树：out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work（直接改源码时 stamp 不需变）

## 下一步（明天）
1. 重构 source storage 启动：不在 bsd_init 里强制 OSKextLoad；改为内核线程轮询 `OSMetaClass::getMetaClassWithName("IOBlockStorageDevice")` 或 `OSKext::kextWithIdentifier(...)->isLoaded()`，
   等正常启动流程把 IOStorageFamily/APFS 加载后，再创建 UFS 块设备；bsd_init 的 setconf/vfs_mountroot 有重试循环，可等待。
2. 若 kext 正常流程不会启动它们，再考虑：延迟线程里调用 OSKextLoad（非 bsd_init 上下文），或修 IOStorageFamily 崩溃根的初始化状态。
3. root 挂载成功后：验证 23F84 用户态启动，再执行 23G90 换装（swap-23G90.sh）。