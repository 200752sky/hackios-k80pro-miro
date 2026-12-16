#!/bin/bash
# 23G90 root 快速换装（在 23F84 root 链路验证通过后执行）
# 做法: 保留 23F84 内核构建引用（kernelcache/kexts），只把 root 策略/ADT/窗口换成 23G90。
# 备份在 $BACKUP，失败可用 99-restore-23F84.sh 还原。
set -euo pipefail

MIRO=/home/g12233/miroboard-main
UX=/home/g12233/UniXNU-main
OS_BUILD=ipados-26.5.2-23F84
IPSW=/mnt/i/MacShare/ios26-tools/iPhone18,2_26.6.2_23G90_Restore.ipsw
SWAP=/mnt/g/ios26/ios26-23G90
DATA_SEED=/mnt/g/ios26/data-ramdisk-23F84.img
CHIP=0x9a3c5f1d2b4e6780
OS_UUID=f88186a7-e6b9-4c11-a0c9-ce7e47f455fb
OS_SHA=48740c30cf844852f724190c46f5b85315595cf7971b273d5193906422bb6d62
SYS_UUID=4fea6e65-461c-4592-814c-142e4467acef
SYS_SHA=2e54ea5d13e99de064b3167e20173eac2403bcbb1edcda8d4cdaf12f5c52a4f2

BACKUP=/mnt/g/ios26/backup-23F84-$(date +%Y%m%d-%H%M%S)
mkdir -p "$BACKUP/policies"
cp -a "$UX/profiles/os/$OS_BUILD/profile.toml" "$BACKUP/profile.toml"
cp -a "$MIRO/board.toml" "$BACKUP/board.toml"
cp -a "$MIRO/scripts/policies/$OS_BUILD" "$BACKUP/policies/"
echo "backup: $BACKUP"

echo '[1/4] 写 23G90 root 策略'
mkdir -p "$MIRO/scripts/policies/$OS_BUILD/OS" "$MIRO/scripts/policies/$OS_BUILD/SystemOS"
cp -f "$SWAP/policy-os/manifest.header.bin"       "$MIRO/scripts/policies/$OS_BUILD/OS/manifest.header.bin"
cp -f "$SWAP/policy-os/trusted-key.bin"           "$MIRO/scripts/policies/$OS_BUILD/OS/trusted-key.bin"
cp -f "$SWAP/policy-systemos/manifest.header.bin" "$MIRO/scripts/policies/$OS_BUILD/SystemOS/manifest.header.bin"
cp -f "$SWAP/policy-systemos/trusted-key.bin"     "$MIRO/scripts/policies/$OS_BUILD/SystemOS/trusted-key.bin"

echo '[2/4] 更新 OS profile 的 [root] 与 payload ADT UUID'
python3 - "$UX/profiles/os/$OS_BUILD/profile.toml" "$OS_UUID" "$OS_SHA" "$SYS_UUID" "$SYS_SHA" <<'PY'
import re, sys
p, os_uuid, os_sha, sys_uuid, sys_sha = sys.argv[1:6]
s = open(p).read()
s = re.sub(r'^os_volume_uuid = ".*"$', f'os_volume_uuid = "{os_uuid}"', s, flags=re.M)
s = re.sub(r'^os_image_sha256 = ".*"$', f'os_image_sha256 = "{os_sha}"', s, flags=re.M)
s = re.sub(r'^systemos_volume_uuid = ".*"$', f'systemos_volume_uuid = "{sys_uuid}"', s, flags=re.M)
s = re.sub(r'^systemos_image_sha256 = ".*"$', f'systemos_image_sha256 = "{sys_sha}"', s, flags=re.M)
s = re.sub(r'^root_match_volume_uuid = ".*"$', f'root_match_volume_uuid = "{os_uuid}"', s, flags=re.M)
open(p,'w').write(s)
print('profile updated')
PY
python3 - "$MIRO/board.toml" "$OS_UUID" <<'PY'
import re, sys
p, os_uuid = sys.argv[1], sys.argv[2]
s = open(p).read()
s = re.sub(r'^root_match_volume_uuid = ".*"$', f'root_match_volume_uuid = "{os_uuid}"', s, flags=re.M)
open(p,'w').write(s)
print('board updated')
PY

echo '[3/4] 重建内核与 payload（嵌入式 root anchor/headers 换成 23G90）'
cd "$UX"
./unixnu build kernel --os 26 -D "$MIRO" > "$SWAP/build-kernel-23G90.log" 2>&1
./unixnu build payload --os 26 -D "$MIRO" --data-ramdisk "$DATA_SEED" --unique-chip-id "$CHIP" > "$SWAP/build-payload-23G90.log" 2>&1

echo '[4/4] 构建 23G90 unixnu 窗口镜像'
./unixnu build userdata --os 26 -D "$MIRO" --ipsw "$IPSW" --unique-chip-id "$CHIP" \
  --data-ramdisk "$DATA_SEED" \
  --object OS.vroot="$SWAP/policy-os/hashes.bin" \
  --object SystemOS.vroot="$SWAP/policy-systemos/hashes.bin" \
  > "$SWAP/build-userdata-23G90.log" 2>&1

echo '完成。检查日志:'; tail -5 "$SWAP/build-userdata-23G90.log"
echo '下一步: fastboot flash unixnu out/miro/ipados-26.5.2-23F84/miro/userdata/userdata-root.img'
echo '备份: '"$BACKUP"