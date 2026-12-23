#!/system/bin/sh
# KernelSU Action: switch active slot from Android (_a) to xnuloader (_b) and reboot.
# BootControl AIDL IBootControl/default: 9 = setActiveBootSlot(int), 1 = getActiveBootSlot().
set -e
OUT=$(service call android.hardware.boot.IBootControl/default 9 i32 1)
echo "setActiveBootSlot(1): $OUT"
case "$OUT" in
  *"Result: Parcel"*) ;;
  *) echo "setActiveBootSlot(1) failed"; exit 1 ;;
esac
sleep 1
ACTIVE=$(service call android.hardware.boot.IBootControl/default 1)
echo "active slot: $ACTIVE"
case "$ACTIVE" in
  *"00000001"*) ;;
  *) echo "active slot is not b (1); not rebooting"; exit 1 ;;
esac
sync
reboot
