#ifndef _ANNIBALE_BOOT_DEFAULTS_H
#define _ANNIBALE_BOOT_DEFAULTS_H

/*
 * miro (Redmi K80 Pro) minimal boot-default table.
 *
 * K90's v0.3.3 table is deliberately NOT copied: its display, GPU and other
 * defaults belong to K90.  Put here only arguments that nothing but the kernel
 * reads and that are safe defaults for miro.  A value on the command line
 * always wins; boot_defaults=0 turns this table off.
 *
 * Note: in K90 v0.3.11 adreno8_hfi_speed.inc, adreno8_ifpc=0 automatically
 * disables both GPU bus rest and RSCC unit sleep.
 */
#define ANNIBALE_BOOT_DEFAULTS \
	"ufs_native_auto_hibern8=2 " \
	"lowdma=0xc9238000 lowdma_mb=128 " \
	"sensors_accel_diag=1 sensors_gyro_diag=1 sensors_mag_diag=1 " \
	"adreno8_ifpc=0 gemnoc_qos=1 "

#endif /* _ANNIBALE_BOOT_DEFAULTS_H */
