# miro 转向 K90 方案的移植评估（2026-12-04）

## 一、可行性关键结论（已实测）
- 本地 XNU 源码树版本 = **xnu-12377.121.6**（git ac9718f），与 K90 `xnu26/` 的目标版本**完全一致**。
- 把 K90 的 **87 个 xnu26 补丁**逐一 `git apply --check` 到我们的源码工作树：**87/87 全部干净通过，0 冲突**。
  → 内核侧「补丁兼容性」已消除，可直接在 Linux 用 UniXNU 工具链构建，不需要 macOS。

## 二、K90 的 storage/root 架构（与 miro 现状的差异）
| 层 | K90 做法 | miro 现状 |
|---|---|---|
| 初始根 | loader 发布 4 MiB 引导卷 `flashboot.apfs` 为 RAMDisk → `/dev/md0`，启动参数 `rootdev=md0`（不带 rd=，否则 launchd 进恢复模式）；辅助盘 18–20 MB 为 RAMDisk1 → `/dev/md1` | 无 md0；当前用 ESP/ADT 传内核 + 数据 seed |
| 切根 | `stage0` 挂 md1 到 `/annibale` 执行 `sbin/init`；init 用内核 APFS 从 `/dev/ufs_darwin` 只读挂载系统卷（`root_apfs=ufs_darwin ufs=2 ufs_native=1`），再 `kern.annibale_switch_root` | 靠 Apple IOStorageFamily + Apple APFS kext（当前死锁/崩溃点） |
| 文件系统 | 内核**自带 APFS 实现**（约 9.4k 行）+ UFS 块设备驱动（约 4.5k 行）+ apfs 检查/写入（1.9k 行），完全不使用 Apple 的 IOStorageFamily/APFS kext | 走 Apple kext 路线（已证明在自编译内核中类注册 ABI 不匹配） |
| 持久化 | `darwin_var` 分区 + 内核 ANNFS001 持久化层（/private/var） | 未实现 |
| 系统卷部署 | 原始 os.dmg / systemos.dmg / appos.dmg 按 4 KiB 对齐顺序写入 UFS `darwin` 分区，内核按需读取 | 我们已有 23F84/23G90 的**解密后原始 APFS 镜像**（23F84: 8.75G+5.22G；23G90: 9.77G+5.26G+14.7M），可直接复用 |
| 引导器 | 常驻 loader（boot_a）+ USB 上传 payload、ramdisk 发布、槽位管理 | Mu-Silicium UEFI + DarwinBoot shim + FAT ESP 载荷（fastboot boot） |

## 三、移植工作分解（建议按阶段）
### Phase A：内核存储栈编译通过（离线，0.5–1 天）
- 新建 `profiles/os/miro-k90`（或独立分支）：XNU 补丁集 = K90 xnu26 全部补丁（87 个，已验证可套用）+ 精简后的 miro 设备补丁（BootProgress、串口/panic 输出、SMP/CPU 等，不含 SourceStorage/Apple kext 相关补丁）；
- 拷贝 K90 自定义源码：`bsd/miscfs/apfs/*`、`bsd/dev/annibale/annibale_ufs*`、`annibale_apfs_check*.c`、nvram/switch_root 相关文件；
- 在 UniXNU 里构建出 kernel.macho（先不刷机），确认编译/链接通过。

### Phase B：引导与 md0 根（1–2 天）
- 构建最小 4 MiB 引导卷（可先用自写最小 stage0：挂 md1 / 打印 / 挂 APFS 只读验证，不依赖完整 K90 用户态）；
- 扩展 DarwinBoot/shim：把 ESP 里的 `bootvolume.img`、`aux.img` 作为 `RAMDisk`/`RAMDisk1` 写进 ADT memory-map，启动参数加 `rootdev=md0 ufs=2 ufs_native=1 root_apfs=ufs_darwin`；
- 目标：内核以 md0 为根启动、执行 stage0、屏幕/串口能看到日志。

### Phase C：APFS 系统卷只读挂载 + 切根（2–4 天）
- 在 unixnu 分区按固定偏移写入原始 APFS 容器（os.dmg/systemos.dmg/appos.dmg；23F84 先做基线，23G90 随后），内核 UFS+APFS 读取；
- 用最小 init 依次验证：读卷 → 文件系统树 → 关键文件（launchd 等）→ `kern.annibale_switch_root` 到系统卷；
- 目标：iOS 用户态 launchd 启动（可能先黑屏/无 GPU，但进程起来）。

### Phase D：完整 K90 用户态 + 驱动适配（数周，后续）
- 用 K90 userland 仓库构建 stage0/init/aux disk（需 macOS/Xcode 或 Docker，用户已有 Mac；也已有 23G90 用户态 tar）；
- miro 专属驱动/服务（面板、触摸、GPU/Adreno、音频、WiFi、电池等）按需移植（miro 仓库已有部分，K90 有参考实现）；
- ANNFS 持久化 /private/var、Cryptex 嫁接、TrollStore 等。

## 四、风险与前提
1. 引导器差异：K90 用常驻 loader 发布 RAMDisk；我们需要在 Mu/DarwinBoot/ESP 载荷体系里实现等价功能（可控，Phase B）。
2. 用户态构建：stage0/init/aux disk 来自 K90 userland 仓库，需要 Mac/Xcode 或 Docker；可先用自写最小 stage0 完成内核侧验证。
3. 设备差异：K90=annibale，miro=Pagani/SM8750 平台，K90 的外设驱动不能直接照搬；存储栈（UFS/APFS）是通用 SM8750，风险较低。
4. 需要重写 unixnu 分区布局（写入原始 APFS 容器），Android 分区不受影响；需你确认允许重写 unixnu。
5. 阶段 C 之后才能看到真正的 iOS 用户态；初期无图形（GPU 驱动后续）。

## 五、立即可做（无需手机交互）
1. 在临时 git worktree 套用全部 87 个 K90 补丁 + 拷贝存储相关源文件，跑通 UniXNU 编译（Phase A）；
2. 梳理 K90 补丁中「存储/根/切根」所需的最小集合，剔除 annibale 外设驱动补丁；
3. 设计 unixnu 分区内部布局（os/systemos/appos/darwin_var 偏移表）并写部署脚本；
4. 修改 DarwinBoot/shim 的 RAMDisk 发布逻辑与 payload 构建。
---

## Phase A 进展（2026-12-04 12:20 更新）

### 重大发现：K90 仓库里已有 miro 平台支持（上一轮工作留下）
- `hackios-xnu-kernel/common/devices/miro.conf` + `miro.platform.c`（设备 profile：UEFI_TARGET=miro、DTB、FB_BASE=0xFC800000、PAYLOAD_BASE=0xF0000000 等）；
- `xnuloader/platform_private.h` 已含 `platform_miro`（GIC 0x16000000/0x16080000，与 annibale 同构）；
- `hackios-xnu-kernel/out/` 已有 **handoff-loader-miro.img … miro7.img**（2026-12-01 构建的 K90 loader 镜像，可 fastboot boot）→ Phase B 的 loader 侧可直接复用。

### 已在 Linux 上验证
- K90 的 87 个 xnu26 补丁对我们的 `xnu-12377.121.6` 源码 **87/87 干净套用**；
- 套用后直接编译：Linux 工具链可进入编译，卡在两类**环境缺口**（非 K90 补丁问题）：
  1. Apple 私有内核头（TrustCache / CoreEntitlements V2 / CodeSignature）——本机已有副本：`/home/g12233/hakios-xnu-kernel-git/include/external/`；
  2. 缺少 UniXNU 的 BCM2837/非苹果兼容补丁栈（`patches/xnu-12377/*`，共 65 个，全部可在干净源码上套用）。
- 合并测试：先套 65 个 base 兼容补丁 → K90 系列 **72/87** 可套，**15 个冲突**集中在：
  `bsd_init.c、kern_priv.c、sys_work_interval.c、bind_vfsops.c、mockfs_fsnode.c、vm_unix.c、IOService.cpp、KernelConfigTables.cpp、MakeInc.def、pmap.c/h、proc_reg.h、conf/files.arm64、pexpert arm64 Makefile、board_config.h`；
  属于两边都改同一文件的板级/平台层差异，需要手工合并。

### 下一步（Phase A 继续）
1. 建立合并工作树：K90 补丁 + base 兼容补丁（按依赖顺序），解决 15 个冲突（保留 miro 的 BCM2837/PAC/4K 分页补丁，K90 平台代码用其新文件）；
2. 复制私有头到 fakeroot，重新编译到 `mach.development.bcm2837` 链接通过；
3. 产出 miro 版 kernel.macho 并接入现有 UniXNU payload 打包（先用 K90 loader/handoff 链验证）。

## Phase A 里程碑（2026-12-04 12:50）

- 合并工作树 `/home/g12233/xnu-k90-first` 已完成：K90 87 补丁 + UniXNU base 兼容补丁（65 中 64 生效，`non-apple-iommu-bootstrap` 待手工合并）+ K90 全部 xnu/files 覆盖层 + 私有头；
- 冲突解决：bcm2837-machine-config 手工应用（新增 2 个文件 + MakeInc.def 修改）；pmap.c/h 用 miro 版本；apple_arm64_cpu.h 用 miro 版本；mockfs 暂时从 bsd/conf/files 移除；amcc 文件加 apple_amcc 条件；sart_bootstrap 加非 Apple stub；KernelSupport 库改为可选；
- **结果：所有源码编译通过（约 39 万行构建日志无编译错误），只剩链接阶段 5 个未定义符号**：
  1. `_CleanPoC_DcacheRegion_Force_nopreempt_nohid`（miro ArmCpu 平台归档）
  2. `___llvm_profile_get_size_for_buffer_internal`（PGO stub，miro-pgo-stubs.patch 提供）
  3. `___llvm_profile_write_buffer_internal`（同上）
  4. `_ml_device_is_prod_fused`（miro ArmCpu 平台归档）
  5. `_ml_enable_monitor`（miro ArmCpu 平台归档）
- 下一步：应用 `miro-pgo-stubs.patch`；把 UniXNU 的 miro 平台代码接进来（`scripts/build-cpu-desktop-kernel.py` / XNU_ARMCPU=1 生成的 `build/armcpu/libArmCpu.a`，正是 miro SoC 移植本体），或先用临时 stub 归档打通一次链接；然后重跑链接得到 miro 版 kernel.macho。
