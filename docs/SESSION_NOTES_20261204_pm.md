# miro iOS26 bring-up — 2026-12-04 下午（接手压缩摘要后）

## 0. 结论更正：上午「原厂驱动把 UEFI 搞崩」的判断是错的

- 真因：**用错了 UEFI 源码树**，黑屏与 DisplayDxe/USB 无关。
- 证据（FD 指纹）：auto1…auto24 全部镜像内嵌的 FD 前 8 字节 = `567091763e480ca8`，
  它逐字节等于 `/home/g12233/mu/Mu-Silicium-main/Build/miro2Pkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd`
  （2026-12-03 00:10 构建）。也就是说 auto 系列从头到尾没重编过 UEFI，只换了 ESP 里的 kernel.macho。
- 而 `mu-silicium-miro`（miroPkg）构建出来的 `2e8161e6…` 里**整条引导栈都不存在**：
  缺 `UniXNU` / `UniXNUDxe` / `UniXNURamDiskDxe` / `DarwinBoot` / `SimpleFbDxe` / `ACPI` / `PmicKeysDxe` / `Shell`。
  这种 FD 用 `fastboot boot` 必然是黑屏 + 复位，和加不加原厂驱动毫无关系。
- 因此「二分注入原厂 DXE 驱动」的计划作废：那 20 多轮实验全部建立在不会引导的 FD 上。
- 附带结论：`uefi-miro` / `mu-silicium-miro`(miroPkg) / `Mu-Silicium-main`(miro2Pkg) 是三条不同血统；
  能在这台机器上跑的只有 **miro2Pkg**。

## 1. 回滚与验证（压缩摘要第 1 步）

- `miro.fdf` 已回滚为 `FV = FVMAIN_COMPACT`（备份 `miro.fdf.before-uncomp`）；
- `Include/DXE.inc` 已恢复 107 行原样（12 行的试验版另存 `DXE.inc.trimmed`）；
- `miro.dsc` 的 `USE_CUSTOM_DISPLAY_DRIVER` 已复原为 1；
- 重建 `mu-silicium-miro` 成功（12 s），FD = `2e8161e6…`（正是 13:48 黑屏那版）。
  说明该树 13:36 之后的改动已无法再产出 `56709176…`，即**该树目前产不出能引导的 FD**。

## 2. 可复用的 FD 取证工具（本会话新写）

- `work/fv_rebuild_lib.py`：解 LZMA → 外层 FV → 内层 FV → FFS；改完原样重组并回压。
  自检：不做任何修改时，重组结果与原内层 FV **逐字节一致**（0 差异）→ 工具可信。
- `work/patch_palette2.py`：原地改 `DarwinBoot` 里 `MiroTrace` 调色板（stage 8 由黑改成白），
  只动 3 个字节，FV/FFS 头校验和仍为 0。
- 产物 `work/miro2_fd_trace8.fd` = 已知好 FD + 该探针（`2019c179…`）。
- 另：`work/patch_fd_generic.py` 可换任意 FFS 模块的 PE（原 `patch_fd_unixnu_pe.py` 的通用版）。

## 3. K90 测试镜像（已生成，待真机）

| 文件 | 大小 | sha256(前 16) | FD |
|---|---|---|---|
| `G:\ios26\boot26-k90-1.img` | 49,475,584 | `9015b7e2…` | trace8（stage8 白） |
| `G:\ios26\boot26-k90-1-safe.img` | 49,491,968 | `c45921ad…` | `56709176…` 原样 |

两者 ESP 相同：`/EFI/UniXNU/Payloads/kernel.macho` = `kernel-k90-miro.bin`（打补丁后），
`flashboot.apfs` = 新建的带 stage0 的引导卷，`unixnu.toml` 用 K90 cmdline（rootdev=md0 等）。

### 为了让镜像能跑，修掉的三个坑
1. auto 镜像的 kernel blob 后面还挂着 **3104 B FDT**（`append_dtb=true`，`d00dfeed` 开头），漏掉必挂；
2. K90 内核是 `MH_EXECUTE` + `cpusubtype 0x80000002`，DarwinBoot 的 `ParseKernel` 直接 reject；
   把 cpusubtype 改成 0（纯头部元数据，4 字节）后可通过，LC_UNIXTHREAD 入口 `0xfffffff00751b488` 合法；
3. DarwinBoot 的 `RamdiskLayout` 接受裸 APFS（≤256 MiB），所以 `initrd` 直接给 APFS 容器没问题。

### 判读方法（MiroTrace 整屏填色）
- 屏幕闪 `1→2→…→7` 后**变白** → 已跳进内核（本次新增的 stage8 白色探针）；
- 停在某个颜色 → 卡在该阶段（1 入口、2 读到 kernel、3…7 分配窗口/取内存图）；
- 一直是黑 → shim/FD 根本没起来（那就换 `-safe` 那张试）。

## 4. 本会话新发现的两个硬缺口

1. **旧 `flashboot.apfs` 是空壳**：4 MiB 里只有 5,469 字节非零，只有目录项（`sbin/launchd` 等名字），
   没有 stage0 的内容。直接用它一定起不来。
   已用 `/home/g12233/hackios-userland/tools/apfs/mkapfs.py` 重建（1024 块，9 块数据，stage0 在 0755）。
2. **现成 stage0 不是 miro 的**：prebuilt 的是 redwood 版（挂 `/dev/md1` 到 `/redwood` 再 exec
   `/redwood/sbin/init`）。miro 上没有 md1 → 它一定失败。
   miro 自己的 stage0 源码在 `G:\ios26\k90-boot\stage0-min.c`，但二进制不在（52,928 B 那个已丢）；
   Linux 侧有 clang 21 + ld64.lld，可交叉编 arm64 Mach-O，不必回 Mac。

## 5. 结构性限制（K90 方案要落地必须补）

- DarwinBoot 只发布 **一个** RAMDisk（md0）；K90 需要 `RAMDisk1`（md1 = aux 盘，18–20 MB）。
  源码在 `Mu-Silicium-main/DarwinBootPkg/Driver/DarwinBoot.c`（AdtNode 里按属性名找节点），
  补 `RAMDisk1` 后即可让内核出 md1。
- aux 盘（root26.apfs）本机没有，需要 K90 userland 构建产物。
- miro2Pkg 的 FD 目前**不可重现**（树有漂移）；要改 DarwinBoot 就得重编并真机验证整条链。

## 6. 建议顺序

1. 真机 `fastboot boot boot26-k90-1.img`，只回答一个问题：**K90 内核在 miro 上能不能起来**（看白色）；
2. 离线：DarwinBoot 加 RAMDisk1 + 重建 miro2 FD（重编后需真机验证仍能引导）；
3. 离线：编 miro 版 stage0（不依赖 md1 也能先打印/落盘）；
4. 之后才是 Phase C（APFS 系统卷 + switch_root）。
## 7. 无人值守轮次（16:40 起）

### 7.1 已完成的三块（K90 md0+md1 方案）
1. **内核**：`xnu-k90-first/iokit/bsddev/IOKitBSDInit.cpp` 补回 K90 的 `RAMDisk1`→`/dev/md1` 钩子，
   以及 md 根免等 30 s 的 `bsdWait` 钩子；`osfmk/arm64/cswitch.s` 的 `DIT` 改 `s3_3_c4_c2_5`
   （LLVM 24 不认 DIT/TCO，Apple clang 认）；arm64e 重编成功，产物含 `RAMDisk1` 字符串，
   `mach.development.bcm2837` 16,990,384 B（sha 97e36976…）。
2. **DarwinBoot**：新增 `<kernel>.aux` → ADT `RAMDisk1` 发布；分支前 `SetWatchdogTimer(150)`
   作为自恢复保险；编译后只把这一个模块 splice 回**已知好 FD**（其余 106 模块原样）。
   - `miro2_fd_rd1.fd`（sha 484fd9d1…）：RAMDisk1 + 白色 stage8 探针
   - `miro2_fd_wd.fd`（sha 05774d6d…）：再加看门狗
3. **miro 用户态**：手写 arm64 汇编（无 libc，`svc #0x80`）
   - `stage0`：mkdir /annibale → mount devfs → mount md1 → exec /annibale/sbin/init；
     失败路径分别 sleep 40 s / 80 s 后 `reboot(0)`（**用复位延时编码结果**）
   - `init2`（md1 的 /sbin/init）：打印后 sleep 8 s → `reboot(0)`
   - 两个卷用 `mkapfs.py` 打成 4 MiB APFS；ADT 里 `PackedRAMDisk`→`RAMDisk` 并新增 `RAMDisk1`
     （K90 内核不认 PackedRAMDisk/DBRDISK1），已用 DarwinBoot 解析逻辑的 Python 复刻逐字段验证。

### 7.2 真机结果
| 时间 | 镜像 | 结果 |
|---|---|---|
| 14:42 | `boot26-k90-1.img`（旧内核、ADT= PackedRAMDisk） | +100.5 s 回 Android —— 事后判明是 DarwinBoot **拒绝**启动（KeepPacked 与裸 APFS 不匹配），根本没进内核 |
| 16:40 | `boot26-k90-md1.img`（新内核 + RAMDisk/RAMDisk1） | **180 s 未回、之后 USB 完全不枚举**（至今） |

**判读**：md1 与 k90-1 的唯一实质差别就是「引导栈修好了」，因此 md1 的『不再自动复位』
恰恰说明这次**真的跳进内核了**（此前是 UEFI 拒绝后自己复位）。现在卡在内核早期（疑似 md0 APFS 挂载）。

### 7.3 当前阻塞
- 手机处于挂死状态：Windows 侧无任何 USB 设备（无 adb/fastboot/9008），
  说明 AP 挂住且看门狗未接管；**只能物理长按电源 ~10 s** 才能回来。
- 已准备好自恢复版本 `boot26-k90-md3.img`（sha d03d8379…）：
  DarwinBoot 分支前 `SetWatchdogTimer(150)`，加上用户态 8/40/80 s 复位信标；
  下一轮只要设备回来就能**用回 Android 的延时**判断走到哪一步，不需要看屏幕。

### 7.4 恢复后的自动流程（脚本化）
1. `adb reboot bootloader` → `fastboot boot boot26-k90-md3.img`
2. 轮询 `adb devices`，记录回 Android 的秒数 T（≈ 复位延时 + Android 启动 ~30 s）
3. 判读：T≈38 s → init2 跑到了（md1 挂载+exec 全通）；T≈70 s → stage0 到了但 exec 失败；
   T≈110 s → stage0 到了但 md1 挂载失败；T≈180 s → 内核跑到但没进用户态（看门狗兜底）；
   T≈100 s 且 USB 立刻回 fastboot → DarwinBoot 拒绝。
## 8. 22:42 状态（autopilot 6 小时超时）

- 16:51 起的 autopilot 每 15 s 轮询，**6 小时里设备一次都没出现**（adb/fastboot/9008 全无），
  确认手机处于 AP 挂死状态；软件侧无法恢复，只能物理长按电源。
- 又排除了三处静态疑点：
  1. 引导参数结构：DarwinBoot `BootArgs.h` 与内核 `pexboot/arm64/boot.h` 的 `boot_args` ABI 完全一致
     （DeviceTree@0x60、Video@0x28、CommandLine@0x6c、MemorySizeActual@0x478、size=0x480）；
  2. `ml_static_ptovirt()` 就是 `phystokv()` 线性映射 → RAMDisk 物理地址传入合法；
  3. `DarwinEnter` 关中断/清缓存/关 MMU 后 `br x1`，x0~x3 未被破坏（boot_args/entry/owned/size 都对）。
  → 挂点应在内核内部（首要怀疑：K90 的 SMP/CPU 上电与 miro 平台的核间状态不匹配；其次 md0 APFS 挂载）。

- 待用镜像（设备一回来就能跑）：
  | 镜像 | 变量 | sha256 前缀 |
  |---|---|---|
  | `boot26-k90-md3.img` | 看门狗 150 s + 8/40/80 s 复位信标（autopilot2 目标） | d03d8379 |
  | `boot26-k90-md5.img` | K90 最小 cmdline | 41d9c2de |
  | `boot26-k90-md6.img` | `cpus=1 bootcpu=0`（规避 SMP 上电） | eb2f1905 |
- `autopilot2`（job pwsh-272d33be4e604819）：12 s 轮询、14 小时窗口；一旦设备出现，
  自动 `reboot bootloader` → `fastboot boot md3` → 记录回 Android 的延时（adb/fastboot 两种归宿都记），
  结果写 `G:\ios26\autolog\autopilot2.log`。
## 9. 01:40 状态（重要更正 + 关键发现）

### 9.1 更正
md11 那次 +146 s 回 Android 是**用户手动重启**，不是我们的信标。
所以「内核已进用户态」的判断作废：**内核是挂死的**。

### 9.2 已确证的两件事
1. **链路上到内核是通的**：用**原封不动的已知好 FD**（`miro2_fd_good_56709176.fd`）+ 我们的 ESP/ADT/kernel，
   loader 过检、DarwinBoot 交接、内核被进入（黑屏，因为 pristine FD 的 stage8 是黑色）。
2. **splice 路线不可用**：把重编的 DarwinBoot 塞回老 FD 后，loader 报 `returned: Unsupported`，
   即 `LocateProtocol(gUniXNULoaderProtocolGuid)` 失败 = 驱动没被 dispatch；
   而 FFS 头校验和（0x86 与原值一致）、PE 头（machine 0xaa64 / subsys 11 / entry 0x10b0）全部正常。
   → 不再走 splice；要用新代码必须**整包重编 FD**（`Build/miro2Pkg/.../SILICIUM_UEFI.fd`）。

### 9.3 关键发现：K90 内核里没有 miro 平台代码
| 内核 | `miro` | `pagani` | `annibale` |
|---|---|---|---|
| miro 内核（auto24，89 MB） | 2930 | 87 | 0 |
| K90 内核（我们编的 17 MB） | 0 | 0 | 0（源码树里 106 个 annibale 文件） |

→ `xnu-k90-first` 是以 K90/annibale 为基底合并的，**miro 的板级/平台代码没有并进来**。
这解释了为什么 K90 内核在 miro 上黑屏挂死（annibale 的平台初始化在 miro 上跑不通）。

### 9.4 下一步的两条路（需要决策）
| 方案 | 内容 | 代价 |
|---|---|---|
| A. 把 miro 平台移植进 K90 树 | CPU/GIC/timer/内存/PMIC/UART + 板级 | 大，且 K90 树是 annibale 基底 |
| B. 把 K90 存储栈并进 miro 树 | 拷贝 `bsd/miscfs/apfs`、`annibale_ufs*`、`annibale_apfs_check*` + hooks | 中；miro 树在 miro 上已验证能跑到 bsd_autoconf |

建议 B：miro 树已有完整 miro 支持（2930 处 miro 引用、能跑到 OSMetaClass），
K90 存储栈基本是独立新文件，合并主要是 conf/files + bsd_init/vfs 钩子。
唯一风险：miro 树当年的 OSMetaClass 类注册 ABI 问题需要一起解决（或绕开 Apple kext）。
## 10. 黑屏真因（02:00 定位）

**K90 存储栈根本没被编进内核**——合并 `xnu-k90-first` 时丢了两样东西：

| 丢失项 | K90 原树 | 合并后 | 后果 |
|---|---|---|---|
| `bsd/conf/files` 构建条目 | 701 行（含 52 条存储/驱动） | 623 行（**0 条**） | `apfs_*.c`、`annibale_ufs.c` 从不编译 |
| `config/MASTER` 选项 | 有 `options APFS` / `RAMFS` | 都没有 | 即使有条目也编不进去 |

内核二进制验证：`annibale_ufs`/`ufshc`/`apfs_vfsops`/`ufs_darwin` 字符串 **全为 0**。
所以 `rootdev=md0` 时内核里没有任何 APFS 文件系统类型可挂 → 黑屏挂死完全说得通。

### 已修复（待重编验证）
- `config/MASTER` 加回 `options APFS` + `options RAMFS`（备份 `.before-apfs`）
- `bsd/conf/files` 加回 15 条存储相关条目（备份 `.before-apfs`）：
  `annibale_ufs.c / annibale_ufshc.c / annibale_rpmh.c / annibale_image.c / annibale_sparse.c`
  `annibale_apfs_check{,_walk,_write}.c`、`miscfs/apfs/{deflate,zbitmap,lib,write,store,vfsops,vnops}.c`
- 重编任务 job `pwsh-2df1b398701942b7`（日志 `/mnt/g/ios26/work/build_apfs.log`）

剩下的 63 条 K90 条目（adreno8 16 条、annibale 外设、mhi、mockfs、ramfs、pthread）**暂未加回**，
等存储栈跑通再按需补，避免一次性引入编译错误。
## 11. 03:25 关键架构发现：K90 内核依赖常驻 loader

补回构建条目/选项后，存储栈**编译通过**（APFS 7 个 .o、annibale 45 个），但**链接失败**，未定义符号揭示了架构：

```
_loader_return / _loader_log_line        ← osfmk/arm64/loader_return.c（K90 的返回通道）
_AnnibaleDiskStart / _AnnibaleNVRAMStart ← iokit/Kernel/Annibale*.cpp（走 loader 的磁盘/NVRAM）
_mdevgetkernelrange / _gic_v3_spi_attach / _annibale_spmi_lock / _sysctl__kern_annibale_children ...
```

`loader_return.c` 头部写得很清楚：**内核不退出 UEFI**，loader 在 `/chosen/loader-return` 发布一个返回 stub 的物理地址；
内核在 panic/halt/检查点把日志打包、1:1 映射 stub、跳回去，loader 恢复 UEFI 环境再做磁盘/日志/NVRAM 服务。
20 个源文件用到这个 ABI（存储、输入、音频、psci、gic 都有）。

### 含义
- K90 的存储栈**不是自包含的**：`annibale_ufs.c` 的读写要经 `loader_return` 回到常驻 loader 执行；
  `annibale_ufshc.c` 虽然是内核直接驱动控制器，但交接/静默仍依赖 loader 的页结构。
- 我们的引导链（Silicium UEFI + DarwinBoot）**没有实现这个 ABI**，所以链接不过、也跑不起来。
- 这不是补几条构建条目能解决的，是**引导架构**层面的差异。

### 两条路
| 路线 | 内容 | 评估 |
|---|---|---|
| **1. 回到 K90 原生架构** | `fastboot boot handoff-loader-miro7.img`（loader 源码自带 `platform_miro`）+ 正确打包的 `payload.xnup`（kernel + ramdisk(root26.apfs) + rdimage(flashboot)） | loader 侧现成、miro 平台已支持；缺的是 root26.apfs 和一次正确打包 |
| **2. 把 loader ABI 移植进我们的 UEFI** | 在 DarwinBoot/UEFI 里实现返回 stub + 磁盘/日志/NVRAM 服务 | 工作量大（loader_0*.inc ~400 KB 的服务面），但不依赖 K90 的 fastboot 流程 |

建议先走路线 1：那是 K90 设计上的运行方式，miro loader 已编出来过（`handoff-loader-miro7.img`），
我们的 payload 里缺 aux（root26.apfs），先补齐再测。

### 本轮已保留的改动（都在 xnu-k90-first）
- `config/MASTER`: +`options APFS` +`options RAMFS`
- `bsd/conf/files`: +15 条存储条目
- 13 个 K90 源文件补 `#include <vm/vm_kern_xnu.h>`（KMA_* 标志在 xnu-12377 挪了头）
这些是路线 2 的基础，路线 1 用不到但值得留着。
## 12. 10:30 路线 1 实测结果：K90 loader 在 miro 上起不来

### 做了什么
用 K90 自己的工具链做了**两个** 96 MiB 的 sealed loader 镜像（`mkpayload.py` + `reseal-loader-img.py`，
参考镜像 = `handoff-loader-miro7.img`，自带 192 B shim + ~3 MiB 他们的 UEFI FD + 958 KB miro DTB）：

| 镜像 | payload | 结果 |
|---|---|---|
| `loader-miro-ours.img` | K90 内核 + **我们的 stage0 引导卷** | 跳转后 ~1 s 复位，Android 在 +27 s 回来 |
| `loader-miro-stockpayload.img` | K90 内核 + **他们自己的 flashboot.apfs** | 同样复位，Android 在 +42 s 回来 |

A/B 一致 → **不是打包问题，是 loader 本身**。这与 12-04 那次 `handoff-loader-miro7.img` 黑屏复位的结论完全一致。

### 他们的 loader FD 是什么
- 解压后 28,205,840 B = shim(~192 B) + FD(~3 MiB) + XNUP(25 MB)
- FD 里**没有** `UniXNU` / `DarwinBoot` 字符串 → 不是 UniXNU 那套 UEFI，是他们自己的 xnuloader UEFI
  （源码在 `ref-hackios-xnu-kernel/xnuloader/loader_0*.inc`，约 400 KB）

### 结论
两条路线都撞在同一堵墙：**他们的引导代码在 miro 上跑不起来**
- 路线 1：他们的 loader UEFI 立即复位（本次 A/B 证实）
- 路线 2：我们的 UEFI 能跑、能进内核，但内核需要 loader 的 `loader_return` ABI 才能用存储

### 建议（下一步）
把 loader 的**返回 stub + 磁盘/日志服务**实现进我们已经能跑的 UEFI（DarwinBoot 侧），即路线 2 的核心子集：
- 内核侧已经写好（`loader_return.c`、`annibale_ufs.c` 都在树里），只差 loader 侧
- 接口由他们的 `loader_0*.inc` 明确给出（`/chosen/loader-return`、stub 的 x0..x4 传参、请求码）
- 我们的 UEFI 在 miro 上**已被反复验证能跑**（MiroTrace、菜单、进内核）
## 13. 11:40 里程碑：loader 返回契约在我们自己的 UEFI 里打通

### 事实
- 内核里恢复出了 `XNULDRST` 槽（合并时丢了 `start.s`，这是之前一直黑屏的真因）
- DarwinBoot 实现了返回 stub（`Entry.S`: `DarwinSaveLoaderCtx` / `DarwinReturnStub`）+ 插槽补丁 + 日志上屏
- **checkpoint=1 验证**：屏幕显示 `KERNEL CAME BACK / reason 2 code 1` → 内核第一条指令就把控制权交回
- **定时返回验证**（`loader_return_after=20`）：屏幕显示 `reason 0 code 0 / log 4A4 bytes`
  → 内核正常跑 20 秒后自己交回，带回了 **1188 字节日志**

### ABI（从 loader_return.c 的汇编实读，别弄错）
| 寄存器 | 含义 |
|---|---|
| x0 | 日志物理地址 |
| x1 | 日志长度 |
| x2 | reason（0=正常结束/3=非正常/2=checkpoint） |
| x3 | code |
| x4 | intent（iOS 请求关机/重启） |

### 关键的实现细节（都是踩过的坑）
1. **不能再用 GOP/boot services**：内核跑过之后 `gBS->LocateProtocol` 那条路会死；帧缓冲基址/pitch/宽高必须在跳转前缓存到全局变量，返回后直接写内存
2. `DrawLogTail` 内部也必须用缓存版绘制（第一版漏了这处，日志行画不出来）
3. stub 只恢复 TTBR0/TCR/SCTLR/SP 四样东西，都是跳转前存的

### 新内核（arm64，全量重编成功）
`mach.development.bcm2837` 19,111,496 B：`XNULDRST`✓ `apfs_vfsops`✓ `annibale_ufs`(42)✓ `loader_return`(14)✓ `ufs_darwin`(5)✓

### 构建环境终于稳定
- `DARWIN_TRIPLE=arm64-apple-ios26.0`、`UNIXNU_XNU_ARCH=arm64`（K90 内核实测是 arm64、subtype 0、PAC 关）
- `IIG=/opt/unixnu-linux/XcodeDefault.xctoolchain/usr/bin/iig`（否则 IOKit 头生成不出来）
- 必须**干净重编**：make 不跟踪编译参数变化，残留的 arm64e 对象会让链接静默跳过整层 IOKit
- `libfirehose_kernel.a` 只有 arm64e → 用 `bsd/kern/miro_stubs.c` 提供桩符号
## 14. 15:20 状态：内核已跑到 bsd_init 中段，改用无锁标记观测

### 今天达到的位置（远超早上）
- 平台专家 `GenericARMPE: platform "J820MP"` 启动
- **8 颗 CPU 全部 online**（PSCI + GIC 分发器/再分发器地址正确）
- IOKit / IONVRAM / AMFI / Sandbox / vnode / mbinit / knote_init 全部通过
- 卡在 `bsd_init` 的 `eventhandler_init()` 之后

### 关键发现链
1. 内核二进制缺 `XNULDRST` → 合并丢了 `start.s`（黑屏真因）
2. ADT 无 `/arm-io/gic` → 补 SM8750 回退值（gicd 0x16000000, gicr 0x16080000/0x200000, stride 0x40000）
3. `iokit/KernelConfigTables.cpp` 缺 `GenericARMPE` 条目 → `Unable to find driver for this platform` panic
4. `eventhandler_init()` 后的下一条 kprintf 不返回（即使去掉 os_log_with_args）

### 方法论教训
- `for(...) loader_log_putc(*q);` **会被 clang 整体优化掉**——用它的"标记"无效
- make 不跟踪编译参数变化；`EXPORT_HDRS/` 是陈旧副本（12-03），会导致 gic/psci 编成空对象
- 必须 arm64（不是 arm64e）+ 干净重编

### 当前方案：无锁标记通道
- `loader_return.c`: `miro_mark(slot, value)` 写 `loader_log + 0x4000 + slot*4`（裸 volatile，无锁）
- `bsd_init.c`: 各步骤 `miro_mark(N, 0x100N)`
- `DarwinBoot.c`: 返回后读该区域，屏幕第 4–5 行按十六进制显示
- 对应：1001 knote / 1002 eventhandler / 1003 aio / 1004 pthread / 1005 psem / 1006 nwk_wq / 1007 dlil / 1008 socketinit / 1009 domaininit
## 15. 02:15 里程碑：iOS 26 内核在 miro 上跑通用户态

### 决定性的日志（boot26-k90-fork.img 实测）
```
[39.147893]: bsd_init: calling sigint
[39.147931]: bsd_init: calling load_bsd_bootstrap
[39.148153]: bsd_init: done
[39.148157]: bsd_init: bsd_do_post - done
[39.2]:      MiniIOMobileFramebuffer: dsi init / brightness goes to the panel
[67.66]:     GenericARMPE: the slower cores started too: 1 processors running
[119.177059]: PWRD: Restart initiated (Restart) at 0 ms
```

`119 s = 39 s 进用户态 + 80 s` —— 正是我们 stage0 的 **md1 缺失信标**（打印后 sleep 80 s 再 reboot(0)）。
说明 stage0 真的执行了：挂 devfs → 找 md1 失败 → 打印 → sleep → reboot。

### 已跑通的完整链路
UEFI(DarwinBoot 桥接) → loader → DarwinBoot → K90 内核 → GIC/SMP → IOKit →
APFS 根卷 md0（disk0s1 System / disk0s2 Data / disk0s3 Preboot）→ 显示驱动接管面板 →
fork → exec /sbin/launchd（我们的 stage0）→ **用户态代码运行并控制重启**

### 为到达这里修掉/绕过的问题（按发现顺序）
1. 内核二进制缺 `XNULDRST`（合并丢 `start.s`）→ 恢复 K90 源树
2. ADT 无 `/arm-io/gic` → 补 SM8750 GIC 回退值
3. `iokit/KernelConfigTables.cpp` 缺 `GenericARMPE` → 补回（`Unable to find driver for this platform` 消失）
4. `pthread_init` 因 kext 缺失 panic → 改为容错继续
5. `forkproc → pth_proc_hashinit` 空指针 data abort → 加 NULL 保护（**关键**，fork 才能成功）
6. 打印路径问题（os_log_with_args / 控制台环 / 串口）→ 逐个绕过 + 无锁标记通道

### 构建环境最终形态（scripts/build_arm64_env.sh）
- `DARWIN_TRIPLE=arm64-apple-ios26.0`、`UNIXNU_XNU_ARCH=arm64`
- `IIG=/opt/unixnu-linux/XcodeDefault.xctoolchain/usr/bin/iig`
- `xcrun` shim（/home/g12233/bin/xcrun）：转发 clang/nm、回答 --show-sdk-path
- `libpthread_kernel.a` 已用 arm64 重编，但整链（pthread→corecrypto14→封签）未打通，暂用容错补丁

### 下一步
交付 md1（辅助盘）让 stage0 exec 真正的 init：
- DarwinBoot 的 `RAMDisk1` 发布代码已存在；ADT 的 `RAMDisk1` 节点已补；`aux_md2.apfs` 已有
- 验证信号：stage0 打印 `S0:md1 ok` 并 exec init2（init2 打印后复位）
## 16. 03:40 双盘（md0+md1）验证：挂载成功，userland exec 触发 SIGBUS

### 已达成的里程碑（今晚）
- **md1 辅助盘挂载完全成功**：`apfs_mount` 的 enter/parse/open/mount_common 全部 `err=0`
  （关键修法：`mount("apfs", "/annibale", 0, "/dev/md1")`；且 `/annibale` 必须预先打进只读的 md0 卷，
  因为只读根卷上 mkdir 会失败留下 ENOENT）
- **A/B 对照**：stage0 只挂载不 exec 时运行 30.01 秒后准时 reboot（46.17 → 76.18），
  证明挂载路径、stage0 用户态、reboot 全部健康

### 当前唯一阻塞
- 任何 userland `execve()` 都让 pid 1 以 **SIGBUS** 退出：
  `miro: crit exit pid=1 name=init spawned=0 ns=2 code=0x2 rv=0xa sig=10 status=0`
- SIGBUS 来自 `bsd/uxkern/ux_exception.c:72`：Mach 异常 EXC_BAD_ACCESS + KERN_PROTECTION_FAILURE → SIGBUS
- 从 md1 执行 `/annibale/sbin/init` 和从 md0 执行 `/sbin/init2` **表现完全一致**
  → 不是 md1 读取路径问题，而是 userland 发起的 exec 本身出问题
- 但内核自己 exec `/sbin/launchd`(stage0) 是成功的 → 差别在 userland 触发的 exec 路径

### 下一步（明天从这里继续）
1. 造一个最小 init3：`_start: wfe; b _start`（无任何系统调用、不碰栈）
   - exec 后系统挂住（不回 Android）→ exec 成功，问题在 init2 的代码/系统调用
   - 仍然 SIGBUS → userland exec 路径本身有问题，查 exec_finish / ux_exception
2. 备选方案：stage0 用 `fork()+exec` 而不是直接 exec（init 语义上更正统）
3. 检查 ux_exception 的异常端口/`ux_handler_setup()` 在 initproc 上的行为

### 复现用命令（镜像都在 G:\ios26\）
- 挂载+A/B: `boot26-k90-ab.img`（30 秒 sleep → 76.18 reboot ✓）
- 挂载+exec: `boot26-k90-rootexec.img`（SIGBUS）
- 内核: `/home/g12233/k90tree/build/.../mach.development.bcm2837`（含 apfs/crit-exit 诊断）
- stage0 源码: `/mnt/g/ios26/work/stage0/stage0v2.s`（sigprocmask + 正确 mount）
- 卷构建: `mkapfs.py -o flashboot_x.apfs Flashboot=/tmp/fbroot_x`（需含 /annibale、/sbin/launchd、/sbin/init2）
## 17. 03:47 execve 已证明可用（关键突破）

### 实测
- **init3**（纯 `wfe` 死循环，16,448 B）被 stage0 成功 exec：日志在 `apfs mount_common err=0` 后
  继续正常打印 framebuffer DCS 命令，**没有 crit exit、没有 panic** → `execve` 系统调用本身完全正常。
- 因此之前的 SIGBUS 是 **init2 二进制特有**：init2 与 init3 的唯一差别是它会发系统调用
  （`write(1/2)` / `select` sleep / `reboot`）。
- 正在测 **init4** = init3 + 一次 `write(1)` 后死循环，用来确认 userland 系统调用是否安全。

### 关于第 4 步（真 launchd / SpringBoard）的现实约束
- 现有可用素材：
  - `/home/g12233/hackios/ios165/rootfs/` —— **完整 iOS 16.5 rootfs**（含真 `sbin/launchd` 525 KB）
  - `/home/g12233/k90/payload/flashboot.apfs` —— K90 的小 flashboot 卷（内含 sbin/launchd）
- **硬约束**：真 Apple userland（launchd/SpringBoard/dyld）是 **arm64e**（带 PAC）；
  我们当前内核为了能编译通过，是 **arm64（PAC 关闭）** → 无法执行 arm64e 用户态二进制。
- 所以「接真 launchd 看 SpringBoard」的前置条件是：
  1. 内核切回 **arm64e** 构建（早期卡在 `status.c` 的 `pmap_sign_user_ptr`/`jop_pid` 等，需要逐个修）
  2. 找到/构造对应的 iOS 26 rootfs（16.5 的 launchd 与 26 内核 dyld 缓存不匹配，只能先验证 exec 到哪一步）

### 建议的下一步顺序
1. 看 init4 结果：`write` 是否安全（若安全，继续测 sleep/reboot，找出 init2 崩溃的确切系统调用）
2. 并行启动「内核回 arm64e」的可行性调查（列出所有编译错误并评估工作量）
3. arm64e 内核可用后，再谈真 launchd / SpringBoard
## 18. 04:10 execve 已通，内核 exec 栈有 bug，已找到绕行配方

### 逐个隔离实验（全部通过 stage0 mount md1 后 exec 目标程序）
| 程序 | 特点 | 结果 |
|---|---|---|
| init3 | 纯 `wfe`，不碰栈 | ✅ 存活 |
| init4 | 内联 `write(1)`，不碰栈 | ✅ 存活 |
| init6 | 只做一次栈写入 | ❌ SIGBUS |
| init5 | `bl`+栈 | ❌ SIGBUS |
| init2 | `bl`+栈 | ❌ SIGBUS |
| **init7** | **mmap 自建 1MB 栈 → 设 SP → 函数调用 + 栈写入** | ✅ **存活** |

### 结论
- `execve` 系统调用本身完全正常；`write` 等系统调用正常
- **内核在 userland exec 后给进程的栈不可用**（SP 与分配区间不一致）→ 真 Apple 二进制必然崩
- **绕行配方（已验证）**：`mmap(NULL, 0x100000, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANON, -1, 0)`，
  然后 `sp = addr + size`（16 字节对齐），之后所有函数调用/栈操作都正常。
  syscall 号：mmap=197，exit=1，write=4，select=93，reboot=55，mount=167，mkdir=136，execve=59，
  sigprocmask=48（本内核无 SYS_signal），fork=2

### 内核 bug 的具体数据（create_unix_stack 日志）
```
before: us=0x16fe0000 usize=0x0 ualloc=0x100000 custom=0
after:  addr=0x16fd0000 size=0x100000 prot_size=0x4000 us=0x16fe0000
```
- 分配区间 `[0x16FD0000, 0x170D0000)`，但线程实际 SP 不是分配区顶端
- 待修位置：`bsd/kern/kern_exec.c: create_unix_stack()` / `bsd/kern/mach_loader.c: load_unixthread()`
  → 让 `load_result->user_stack` 恒等于 `addr + size`（且同步 `p->user_stack` 与线程 sp）
- 注意：`bsd/arm/vmparam.h` 中 iOS 分支 `MAXSSIZ=1MB`、`DFLSSIZ=1MB-16KB`

### 明天的两条路
A. 修内核栈（1 处赋值），然后可尝试真 launchd（但真 userland 是 arm64e，见第 17 节）
B. 用 init7 配方继续搭我们自己的 arm64 用户态（挂载/读文件/写屏测试）

### 相关镜像
- `boot26-k90-i7.img`：init7 存活（本配方验证）
- `boot26-k90-stacklog.img`：带 create_unix_stack 日志
- `boot26-k90-i3/i4/img`：execve/write 验证
## 19. 12:40 今日两个里程碑 + arm64e 结论

### A. exec 栈根因修复（已验证）
- 根因：`exec_copyout_strings()` 返回的 SP 只有 8 字节对齐，AArch64 要求 16 字节
  → 任何压栈指令触发 EXC_ARM_SP_ALIGN(0x103) → 内核转 SIGBUS
- 修复（bsd/kern/kern_exec.c）：计算 argc 区后把 SP 向下对齐 16 字节，并把
  argc_area/ptr_area/string_area 一起下移，保持 argc 在 SP 指向处。
- 验证：init9 用内核栈执行 `bl probe`(压栈) + `write` + `exit(42)` →
  `crit exit ... rv=0x2a00 sig=0 status=42` ✓

### B. K90 真实 userland 已跑起来
- 把 /home/g12233/k90/root（20MB，mkapfs -z 压到 5.4MB）打进 md0 卷
- stage0 挂 md1 后 exec `/sbin/init90`（K90 的 /sbin/init，arm64 静态 68,992B）
- 日志出现一串 `fast fault ... ftype=5 r=5 -> vm_fault`（取指缺页）→ K90 init 真的在执行
- 之后 `PWRD: PowerOff`（init 找不到 data 卷，按其逻辑停止）

### C. arm64e 结论
- K90 自己的内核也是 arm64 (cputype 0x100000c, cpusub 0)，与我们相同
- K90 root/bin 里 42 个工具是 arm64e（PAC），只有 1 个 arm64 静态（child）
- 我们内核 exec arm64e 二进制（/bin/annsig）→ 立即 panic（caller 落在 IOServicePH::systemHalt 附近，
  panic 文本未能打印，tracer 的 %s 可能遇到非法指针）
- 结论：**要跑真 iOS userland（含 launchd/SpringBoard），内核必须 arm64e**
  当前树只有 `config/MASTER.arm64.bcm2837`，makedefs 无 ARM64E 条目 → 需要新增 arm64e 构建配置

### D. 素材盘点（重要）
- `/mnt/i/MacShare/ios26-tools/iPhone18,2_26.6.2_23G90_Restore.ipsw` —— **iOS 26.6.2 完整固件**
- `/mnt/i/MacShare/iPhone16,2_17.7_21H16_Restore.ipsw` —— iOS 17.7 固件
- `/home/g12233/hackios/ios165/20F66__iPhone10,3_6/dyld_shared_cache_arm64*` —— iOS 16.5 arm64 共享缓存
- `/home/g12233/hackios/ios165/rootfs/` —— iOS 16.5 rootfs（3GB，缺 libSystem 实体）
- `/home/g12233/k90/root/` —— K90 测试 userland（init arm64 静态 + 42 个 arm64e 工具 + lib）

### E. 下一步（建议）
1. 为 arm64e 内核建立构建配置（参考 K90 树原有 iOS 26 arm64e 配置；新增 MASTER.arm64e.bcm2837）
2. 修 tracer 的 panic %s 打印（用指针范围检查防二次 panic）
3. arm64e 内核跑通后，从 iOS 26.6.2 IPSW 提取真 userland（System 卷 + 共享缓存）
## 20. 14:20 arm64e 内核构建成功并在硬件上启动，卡在 PAC 认证

### arm64e 内核已成功构建（关键成果）
`build/xnu/ios-obj/DEVELOPMENT_ARM64E_BCM2837/mach.development.bcm2837`
- 大小 18,995,504，cpusub = 0x80000002（CPU_SUBTYPE_ARM64E）
- 构建修复清单（都在 xnu-k90-first 里）：
  1. config/MASTER.arm64e、MASTER.arm64e.bcm2837（arm64 的副本）
  2. makedefs/MakeInc.def：SUPPORTED_ARCH_CONFIGS += ARM64E；
     SUPPORTED_ARM64E_MACHINE_CONFIGS=BCM2837；MACHINE_FLAGS_ARM64E_BCM2837
     （含 -DCPU_HAS_APPLE_PAC=1）；ARCH_FLAGS_ARM64E；CFLAGS_ARM64E 与各 KERNEL_CONFIG；
     SFLAGS_GEN 加 -DVM_KERNEL_LINK_ADDRESS/-DCPU_HAS_APPLE_PAC/-DHAS_APPLE_PAC；
     INSTINC/EXPINC/COMP_SUBDIRS_ARM64E 别名；LDFLAGS_KERNEL_*ARM64E 别名
  3. 8 个 conf/Makefile.arm64e + files.arm64e + *.arm64e.exports + osfmk/arm64e 副本
  4. osfmk/conf/files.arm64e：machine_routines_asm.s 去掉 'optional nos_arm_asm'
     （PAC 汇编必须编进来，否则链接缺 ml_sign_thread_state 等）
  5. 清空 /home/g12233/k90stub/libK90Stubs.a（保留一个占位目标）避免重复符号
  6. 构建脚本第 851 行改为 ARCH_CONFIGS=${XNU_ARCH_CONFIG:-ARM64}
- 构建命令：bash /mnt/g/ios26/work/build_arm64e_env.sh（XNU_ARCH_CONFIG=ARM64E）

### DarwinBoot 需要接受 arm64e 内核（已修）
- DarwinBoot.c 原来要求 MH_EXECUTE 的 cpusubtype==0；改成接受 0 或 2

### 当前阻塞：PAC 认证失败
```
Fault: PAC Failure from kernel with IA key while branching to x8
PC=OSRuntimeCallStructorsInSection+0x19c, panic caller=_sleh_synchronous_sp1
```
- 内核启动很久（vm_compressor/zone_init/OSLog/firehose/trap telemetry 全部通过）
- 在调用 C++ 静态构造函数（__mod_init_func 表项）时函数指针 PAC 认证失败
- DarwinBoot 的 ApplyFixups 是 **空操作**（返回 EFI_SUCCESS，注释写 'leave chained fixups
  in place so XNU kernel_collection_slide() performs the rebase and PAC signing'）
  → 对 standalone arm64e MH_EXECUTE，需要确认内核自身的 reanchor/签名路径是否覆盖
     __mod_init_func / __auth_ptr，或者由 loader 正确签名
- 下一步：对照 stock XNU 的 arm64e standalone 启动路径（start.s/Reanchor/ptrauth_utils），
  或让 DarwinBoot 实现完整的 chained-fixup + PAC 签名（ProgramPacKeys 已存在）

### 素材
- iOS 26.6.2 IPSW: /mnt/i/MacShare/ios26-tools/iPhone18,2_26.6.2_23G90_Restore.ipsw
- K90 userland: /home/g12233/k90/root（init arm64 静态 + 42 个 arm64e 工具）
## 21. 14:55 战略发现：真 iOS userland 是 arm64（hackios 重编译版）

### 证据
- K90 项目自己的 `payload/kernel.bin`: cputype 0x100000c, **cpusub 0x0 = arm64**
- `/home/g12233/hackios/ios165/rootfs/sbin/launchd`: **Mach-O 64-bit arm64**（不是 arm64e）
- `/home/g12233/hackios/ios165/rootfs/usr/lib/dyld`: **arm64**
- rootfs 3.0 GB；对应 dyld 共享缓存 2.6 GB

→ hackios 项目把整个 iOS 16.5 用户态**重编译/替换成 arm64**，配合 arm64 内核运行。
**结论：要跑真 userland，我们已有的 arm64 内核才是正确目标；arm64e 是另一条（Apple 原厂二进制）路线。**

### 当前真正瓶颈：用户态交付体积
- ESP 固定 160MB；rootfs 3GB → 无法用 fastboot boot 的 payload 交付
- 可选方案：
  a) 把 rootfs 放到手机某个可用分区（需要写分区，用户此前只禁止刷 Android 分区）
  b) 从共享缓存提取最小集合（dyld+libSystem+libdispatch+libxpc…），但 SpringBoard 需 UIKit/CoreGraphics，估计 >500MB
  c) 继续用我们自己的 arm64 小 userland（已验证可跑），做功能验证

### arm64e 路线的现状（若仍要走）
- 内核已能构建并在硬件启动（cpusub 0x80000002）
- 卡在 PAC：`IOCommand::operator new` 等间接调用认证失败
- 根因：`__TEXT,__thread_starts` 仅 120 字节（不完整），因为链接没用 `ld-classic`；
  工具链里也没有 ld-classic（find 无结果）
- 若继续：需自行生成完整 thread_starts 表，或让 loader 完成全部 PAC 签名（工程量大）
## 22. 16:45 重大发现：上一条链（UniXNU）能启动，panic 在 NativeUfs::start

### 启动结果（boot26-oldunixnu.img = 上个工程的 boot.img）
内核起来了，有真正的文本 panic 屏（黑底、彩色条、可读回溯）——说明显示/控制台/驱动匹配框架都在工作：
```
OnePlus 13T / XNU PANIC   (标题字符串来自共享树)
caller 0xfffffff00c021120
BACKTRACE: F01 panic_trap_to_debugger / F02 Assert / F03 NativeUfs::start+0x1b8
           F04 IOService::startCandidate / F05 probeCandidates / F06 doServiceMatch
last stage: IST 0 IOHIDEventDriver matching
HALTED; no software reboot   (SCREEN TEXT CLIPPED)
```

### 定位到的关键源码
- `/home/g12233/UniXNU/out/feeds/ShengUfs-38c19c2b/` = 该内核的 UFS 根驱动（NativeUfs.cpp + RootLayout.h）
- `RootLayout.h:108`: `static const char wanted[] = "userdata";`
  → 驱动在 LUN0 GPT 里找**名为 "userdata" 的分区**
- 但我们手机上的 13.12 GiB 安装在 **"unixnu"** 分区（sda35），不是 userdata（sda34）
- → **高度怀疑分区名不匹配**（panic 文本被屏幕裁掉，尚未直接确认）

### 上一条链的启动配置（旧 ESP 里的 unixnu.toml）
内核 kernel.macho 125,820,928 B，args 里有关键项：
`native-ufs-root=1 native-ufs-diagnostics=1 native-source-storage=1 offline-apfs-load=1`
`sheng-*`（显示/GPU/touch/panel/vsync 全开）、`cpus=8`、`debug=0x14e`

### 构建/修复线索
- 该内核的构建树：`/home/g12233/UniXNU/out/miro/ipados-17.7.11-21H461/miro/tree/`
- 二进制：`.../miro/kernel/kernel.macho`（127MB，Dec1）、`.../miro/payload/payload.img`（160MB）
- 修复思路：把 NativeUfs 的分区名改成 unixnu（或两者都接受）→ 重新构建该内核 → 重打 boot.img

### 当前两条线的状态
| 线 | 内核 | 存储访问 | 状态 |
|----|------|----------|------|
| K90 (xnu-k90-first) | arm64，启动到 userland exec ✓ | ❌ 需 UEFI UFS 驱动（FV 里没有） | 缺 loader block |
| UniXNU (out/miro) | 启动到 IOHID ✓ 有文本 panic 屏 | ✅ 自带 SHNGROOT 驱动（NativeUfs） | panic 在 NativeUfs::start |
## 23. 17:05 二进制补丁试验 + panic 消息不可见的根因

### 试验结果
把 kernel.macho 里 `wanted[]`（ASCII "userdata\0"，偏移 0xf628b）改成 "unixnu\0\0\0"，
重打 boot.img 后刷入 → **panic 与之前完全相同**（同一回溯、同一 caller）。
root seq 从 a 变 b、last stage 从 "IST 0 IOHIDEventDriver matching" 变为 "IST 1 IOHIDResource ready"，
说明有推进但断言仍在 NativeUfs::start（Assert 调用点相同）。

### panic 消息为什么看不到
- 内核里的 BootProgress 是**旧版本**：把 10 帧回溯打印在消息之前
- 新版本（miroboard-main/drivers/BootProgress/BootProgress.c，Dec 4）改为：
  `MESSAGE N321` → 消息 → BACKTRACE → last stage → root（见 740-753 行）
- 旧版消息在回溯之后 → 被 panic_limit 裁掉 → 屏幕只显示 SCREEN TEXT CLIPPED

### 没能拿到 panic 日志
- userdata(sda34) 最后 32MB：无 panic 文本
- unixnu(sda35) 最后 32MB：无 panic 文本
- 原因：没开 sheng-log=1，且本机没有 annibale_nvram 分区

### 重编内核被卡住
`./unixnu build kernel` 失败于设备补丁漂移：
`miroboard-main/patches/xnu/pagani-bootstrap.patch` 无法应用（kern_exec.c:8096 上下文不匹配）
（先 `./unixnu tree` 重组树也无法解决，属 feed 版本与补丁不匹配）

### 下一步（优先级）
1. 修补丁漂移：手工应用/重生成 pagani-bootstrap.patch，让 `./unixnu build kernel` 能跑
2. 用新版 BootProgress（消息在回溯前）重编 → panic 消息可见 → 定位断言真正原因
3. 备选：boot args 加 `sheng-log=1` 把日志写到 userdata 尾部再读（有数据风险）
