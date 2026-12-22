#!/bin/bash
set -u
MODE="$1"
F=/home/g12233/miroboard-main/drivers/BootProgress/BootProgress.c
sed -i "s/^#define MIRO_AUTOTEST .*/#define MIRO_AUTOTEST $MODE/" $F
grep -n '^#define MIRO_AUTOTEST' $F
cd /home/g12233/UniXNU-main || exit 1
echo "=== autotest build mode $MODE $(date +%H:%M:%S)"
./unixnu build kernel --os 26 -D /home/g12233/miroboard-main > /mnt/g/ios26/autotest_build_$MODE.log 2>&1
rc=$?
echo "build_rc=$rc $(date +%H:%M:%S)"
tail -3 /mnt/g/ios26/autotest_build_$MODE.log
if [ $rc -ne 0 ]; then echo BUILD_FAILED_MODE_$MODE; exit $rc; fi
K=/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel/kernel.macho
sha256sum $K
cd /mnt/g/ios26 && python3 build_wdog_img.py > /mnt/g/ios26/autotest_img_$MODE.log 2>&1
echo "img_rc=$? $(date +%H:%M:%S)"; tail -2 /mnt/g/ios26/autotest_img_$MODE.log
ls -la /mnt/g/ios26/boot26-wdog.img
echo AUTOTEST_BUILD_DONE