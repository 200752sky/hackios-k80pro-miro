#!/system/bin/sh
# KernelSU Action: switch active slot from Android (_a) to xnuloader (_b) and reboot.
# BootControl AIDL IBootControl/default transaction 9 = setActiveBootSlot(int).
set -e
OUT=$(service call android.hardware.boot.IBootControl/default 9 i32 1)
echo "$OUT"
case "$OUT" in
  *"Result: Parcel(	00000000"*) ;;
  *) echo "setActiveBootSlot(1) failed"; exit 1 ;;
esac
ACTIVE=$(service call android.hardware.boot.IBootControl/default 1)
echo "active slot: $ACTIVE"
sync
reboot
