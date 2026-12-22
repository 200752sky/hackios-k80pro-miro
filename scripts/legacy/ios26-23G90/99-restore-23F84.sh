#!/bin/bash
# 还原到 23F84 root 配置：swap-23G90.sh <备份目录>
set -euo pipefail
UX=/home/g12233/UniXNU-main
MIRO=/home/g12233/miroboard-main
OS_BUILD=ipados-26.5.2-23F84
B="${1:?usage: $0 /mnt/g/ios26/backup-23F84-...}"
cp -a "$B/profile.toml" "$UX/profiles/os/$OS_BUILD/profile.toml"
cp -a "$B/board.toml" "$MIRO/board.toml"
rm -rf "$MIRO/scripts/policies/$OS_BUILD"
cp -a "$B/policies/$OS_BUILD" "$MIRO/scripts/policies/"
echo '已还原 23F84 配置；重新 build kernel/payload 即可。'