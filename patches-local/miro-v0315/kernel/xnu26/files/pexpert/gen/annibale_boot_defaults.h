#ifndef _ANNIBALE_BOOT_DEFAULTS_H
#define _ANNIBALE_BOOT_DEFAULTS_H

/*
 * miro (Redmi K80 Pro) minimal boot-default table on K90 v0.3.15 base.
 * A value on the command line always wins; boot_defaults=0 turns this table off.
 */
#define ANNIBALE_BOOT_DEFAULTS \
	"ufs_native_auto_hibern8=2 " \
	"lowdma=0xc9238000 lowdma_mb=128 " \
	"sensors_accel_diag=1 sensors_gyro_diag=1 sensors_mag_diag=1 " \
	"adreno8_ifpc=0 gemnoc_qos=1 "

#endif /* _ANNIBALE_BOOT_DEFAULTS_H */
