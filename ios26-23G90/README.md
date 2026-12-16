# 23G90 换装包（root 镜像替换 + 重签 + Data seed 重建）

前提：23F84 root 链路验证通过后执行。所有文件在共享盘 `ios26-tools/`。

## 已就绪的输入
- `out/ipsw/v57/26/os.dmg`（9,772,728,320 B，raw APFS）sha256 `48740c30…`
- `out/ipsw/v57/26/systemos.dmg`（5,261,754,368 B，raw APFS）sha256 `2e54ea5d…`，卷 UUID `4fea6e65-461c-4592-814c-142e4467acef`
- `out/ipsw/v57/26/appos.dmg`（14 MB）
- 用户态目录树 `ios26/`（rootfs/cryptex/23G90 dyld cache/app cryptex）

## 步骤
1. 全盘扫描补全 os.dmg 卷 UUID：`python3 scan_23g90.py`（已跑）→ `meta2.json`
2. 生成 verified-root 策略（自签 owner key，内核会嵌入其 anchor）：
   `python3 make-policies.py` → `ios26-23G90/policy-{os,systemos}/`
   → 复制到 `UniXNU-main/profiles/os/ios-26.6.2-23G90/scripts/policies/ios-26.6.2-23G90/`
3. 新建 OS profile `ios-26.6.2-23G90`：
   - IPSW: `https://updates.cdn-apple.com/2026SummerFCS/1a337b3d-ffd8-424a-abc4-092b64d551ab/iPhone18,2_26.6.2_23G90_Restore.ipsw`
   - product `iPhone18,2`，boardconfig `V54AP`，platform `t8150`，cpid 33104，bdid 14
   - xnu_version 12377.121.6（与 K90 验证组合一致）
   - kernelcache pin：由 `unixnu ipsw fetch KernelCache --os ios-26.6.2-23G90` 取得后回填 sha256
   - `[root]` UUID/哈希用第 2 步 verification.json
4. 重建内核：`./unixnu build kernel --os ios-26.6.2-23G90 -D /home/g12233/miroboard-main`
5. 重建 userdata：`./unixnu build userdata --os ios-26.6.2-23G90 -D … --unique-chip-id 0x9a3c5f1d2b4e6780 \
     --data-ramdisk <23G90 Data seed> --object OS.vroot=<policy-os/hashes.bin> --object SystemOS.vroot=<policy-systemos/hashes.bin>`
   （数据种子需在 macOS 上用同 IPSW 的 var 镜像生成）
6. `fastboot flash unixnu out/.../userdata/userdata-root.img` → `fastboot boot <kernel+payload 启动镜像>`

## 待办
- os.dmg 卷 UUID（全盘扫描中）
- 23G90 kernelcache/ADT（unixnu ipsw fetch，profile 建好后）
- 23G90 Data seed（macOS `prepare-ram-data.py`）