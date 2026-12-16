# miro iOS26 bring-up — 2026-12-04 上午/中午进展

## 今日主线：从 root mount 无法进入 → 定位到 Apple IOStorageFamily 类注册内部死锁/崩溃

### 已确认的正确路径
1. 禁用 DEV 探针（native_apfs_load_probe 等）后，主线程能完整跑完 bsd_autoconf（MIRO9 标记证明）；
2. 异步线程在 vfsinit 后启动存储栈时会在 IOStorageFamily start 的依赖循环里与主线程死锁（bdevsw_add 的 lck_mtx_lock_spin 卡死）；
3. 改为「等 setconf 进入后再启动存储线程」解决了这个 ABBA 死锁（auto21）；
4. 之后进入 OSRuntimeInitializeCPP → IOStorageFamily 类构造函数 → 类注册（OSMetaClass）流程，
   现在卡在 OSMetaClass::postModLoad 内部：类数量 62、无空槽位（MIRO-MARK k:pm0000003e-ffff），
   但 postModLoad 后续仍在字典/类链遍历中空指针崩溃（pc 0xfffffff00aeae23c，x24=0）。

### 结论判断
- 崩溃点在 OSMetaClass::postModLoad 的重复类检测/字典插入循环内；
- 说明我们**重建的 libkern OSMetaClass（native）与 Apple kext 二进制的类注册流程存在状态/ABI 不匹配**，
  这不是简单空指针，而是类注册的全局状态（sAllClassesDict/sStalled/bootstrap 状态）与预期不同。
- 下一步需要在 OSMetaClass 内部与 Apple 参考实现做逐字段/逐状态对比（当前已有完整 native 符号与反汇编工具链）。

## 已完成的基础设施
- ramoops 内核日志写入已开启并对齐 miro 的 ramoops 区（0xa3500000, console/pmsg 各 2MiB, 64 copies），
  但 Android 启动时会清理该区域，pstore 读取通道暂不可用；
- 全自动测试循环（刷入→自动复位→Android 回来→收集）已可用；
- 所有补丁/源码快照：G:\ios26\patches-local\（xnu-all-current-session.patch 等）；
- 镜像 boot26-auto1..auto24.img 均在 G:\ios26\。

## 下一步（二选一，待定）
A. 继续修 OSMetaClass 类注册（与 Apple 二进制 ABI 对齐；预计还需数小时，成功率中等）；
B. 转向 K90 已验证的 storage-root 方案（ramdisk/mockfs/bindfs，不依赖 Apple IOStorageFamily；工作量大但路径已验证）。