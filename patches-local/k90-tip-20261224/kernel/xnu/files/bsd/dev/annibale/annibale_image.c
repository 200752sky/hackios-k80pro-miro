/*
 * A file of one of this port's RAM disks, by path, for the drivers that want one before there is
 * a root or without asking it: the GPU's firmware (annibale_adreno.c), the Wi-Fi DSP's
 * (annibale_wifi.c), the audio DSP's (annibale_adsp.c) -- "fw/NAME" of the image that travels with
 * the kernel (md1; md0 when there is nothing else) or of the resident one (md0).
 *
 * The image is an APFS container (tools/apfs/mkapfs.py: what userland/build.sh makes).  A file
 * stored as it is in one piece is used where it lies in the RAM disk's memory, as the drivers
 * always did (build.sh has mkapfs.py store fw/ that way: --plain fw).
 * Any other APFS file is read out once by apfs_lib -- the same code as the volume's when
 * mounted, compressed or not -- into memory of its own, and kept: firmware is asked for once
 * or twice a session and its driver keeps it while the phone runs, so nothing gives it back.
 */
#include <kern/kalloc.h>
#include <kern/locks.h>
#include <libkern/libkern.h>
#include <sys/errno.h>
#include <sys/param.h>
#include <sys/stat.h>
#include <sys/systm.h>
#include <miscfs/apfs/apfs_lib.h>

extern dev_t mdevlookup(int devid);
extern int mdevgetkernelrange(dev_t dev, vm_offset_t *base, uint64_t *size);

/* Stage 1: the phone's own modem_a (FAT16 image/NAME), K90 v0.2.8 reader. */
extern bool annibale_ufs_fat16_fw_read(const char *name, uint64_t *size_out,
    volatile void *dst_buf, uint64_t dst_cap);

const uint8_t *annibale_image_file(const char *dir, const char *name, uint64_t *size, int *disk_out);


/* ---- APFS ---- */

struct mem_dev {
	const uint8_t *base;
	uint64_t       length;
};

static int
mem_read(void *ctx, uint64_t off, void *buf, size_t len)
{
	struct mem_dev *m = ctx;

	if (off > m->length || len > m->length - off) {
		return EIO;
	}
	memcpy(buf, m->base + off, len);
	return 0;
}

static LCK_GRP_DECLARE(image_lck_grp, "annibale_image");
static LCK_MTX_DECLARE(image_lock, &image_lck_grp);    /* kept[]: the drivers start beside each other */
static struct {
	int       disk;
	char      path[96];
	uint8_t  *data;
	uint64_t  size;
} kept[64];

/* ---- FirmwarePack (loader, K90 v0.2.8 firmware reader moved to UEFI) ---- */
#include <mach/vm_param.h>
#include <pexpert/pexpert.h>
#include <pexpert/device_tree.h>
#include <vm/memory_types.h>
#include <vm/vm_kern.h>
extern vm_offset_t ml_io_map_unmappable(vm_offset_t phys_addr, vm_size_t size, unsigned int flags);
#define ANN_FWPACK_MAGIC 0x31504B46u
struct ann_fwpack_hdr {
	uint32_t magic;
	uint16_t version, hdr_size;
	uint32_t count, names_bytes;
	uint64_t data_off, total_size;
};
struct ann_fwpack_ent {
	uint32_t name_off;
	uint32_t flags;
	uint64_t data_off, size;
};
static int fwpack_state;
static uint8_t *fwpack_base;
static uint64_t fwpack_bytes;

static int
annibale_fwpack_init(void)
{
	DTEntry mm;
	const void *prop = NULL;
	uint32_t prop_size = 0;
	uint64_t phys = 0, bytes = 0;

	lck_mtx_lock(&image_lock);
	if (fwpack_state != 0) {
		int ok = fwpack_state > 0;
		lck_mtx_unlock(&image_lock);
		return ok;
	}
	fwpack_state = -1;
	if (SecureDTLookupEntry(NULL, "/chosen/memory-map", &mm) != kSuccess ||
	    SecureDTGetProperty(mm, "FirmwarePack", &prop, &prop_size) != kSuccess || prop == NULL || prop_size < 16) {
		lck_mtx_unlock(&image_lock);
		return 0;
	}
	memcpy(&phys, prop, 8);
	memcpy(&bytes, (const uint8_t *)prop + 8, 8);
	if ((phys & 4095u) != 0 || bytes < sizeof(struct ann_fwpack_hdr) || bytes > (64ull << 20)) {
		printf("annibale_image: FirmwarePack range %llx+%llx is not usable\n", (unsigned long long)phys, (unsigned long long)bytes);
		lck_mtx_unlock(&image_lock);
		return 0;
	}
	vm_size_t mapbytes = (vm_size_t)((bytes + 4095u) & ~4095ull);
	vm_offset_t va = ml_io_map_unmappable((vm_offset_t)phys, mapbytes, VM_WIMG_DEFAULT);
	if (va == 0) {
		printf("annibale_image: FirmwarePack at %llx: cannot map\n", (unsigned long long)phys);
		lck_mtx_unlock(&image_lock);
		return 0;
	}
	struct ann_fwpack_hdr *h = (struct ann_fwpack_hdr *)va;
	if (h->magic != ANN_FWPACK_MAGIC || h->version != 1 || h->hdr_size != 32 || h->count == 0 || h->count > 128 ||
	    h->total_size > bytes || h->names_bytes > h->total_size) {
		printf("annibale_image: FirmwarePack at %llx: bad header\n", (unsigned long long)phys);
		lck_mtx_unlock(&image_lock);
		return 0;
	}
	uint64_t names_start = 32 + (uint64_t)h->count * 24;
	if (names_start > h->total_size || h->names_bytes > h->total_size - names_start ||
	    h->data_off < names_start + h->names_bytes || h->data_off > h->total_size) {
		printf("annibale_image: FirmwarePack at %llx: bad directory\n", (unsigned long long)phys);
		lck_mtx_unlock(&image_lock);
		return 0;
	}
	struct ann_fwpack_ent *e = (struct ann_fwpack_ent *)(va + 32);
	for (uint32_t i = 0; i < h->count; i++) {
		if (e[i].name_off < names_start || e[i].name_off >= names_start + h->names_bytes ||
		    e[i].data_off < h->data_off || e[i].data_off > h->total_size || e[i].size > h->total_size - e[i].data_off) {
			printf("annibale_image: FirmwarePack at %llx: bad entry %u\n", (unsigned long long)phys, i);
			lck_mtx_unlock(&image_lock);
			return 0;
		}
	}
	fwpack_base = (uint8_t *)va;
	fwpack_bytes = bytes;
	fwpack_state = 1;
	printf("annibale_image: FirmwarePack at pa %llx: %u files, %llu bytes\n", (unsigned long long)phys,
	    (unsigned)h->count, (unsigned long long)bytes);
	lck_mtx_unlock(&image_lock);
	return 1;
}

static const uint8_t *
annibale_fwpack_get(const char *path, uint64_t *size_out)
{
	if (!annibale_fwpack_init()) return NULL;
	struct ann_fwpack_hdr *h = (struct ann_fwpack_hdr *)fwpack_base;
	struct ann_fwpack_ent *e = (struct ann_fwpack_ent *)(fwpack_base + 32);
	for (uint32_t i = 0; i < h->count; i++) {
		const char *name = (const char *)(fwpack_base + e[i].name_off);
		if (strcmp(name, path) == 0) {
			if (size_out != NULL) *size_out = e[i].size;
			return fwpack_base + e[i].data_off;
		}
	}
	return NULL;
}



static const uint8_t *
apfs_file(int disk, const uint8_t *base, uint64_t length, const char *dir, const char *name, uint64_t *size)
{
	struct mem_dev m = { .base = base, .length = length };
	struct apfs_dev dev = { .ctx = &m, .size = length, .read = mem_read, .read_data = mem_read };
	struct apfs_nx *nx = NULL;
	struct apfs_vol *vol = NULL;
	struct apfs_inode ino;
	struct apfs_cfile cf;
	char path[96];
	uint64_t id = 0, fsize = 0, off = 0;
	uint8_t dt = 0, *data = NULL;
	uint32_t i;
	int error;

	if (length < 4096 || memcmp(base + 32, "NXSB", 4) != 0) {
		return NULL;
	}
	snprintf(path, sizeof(path), "/%s/%s", dir, name);
	lck_mtx_lock(&image_lock);
	for (i = 0; i < sizeof(kept) / sizeof(kept[0]) && kept[i].data != NULL; i++) {
		if (kept[i].disk == disk && strcmp(kept[i].path, path) == 0) {
			*size = kept[i].size;
			lck_mtx_unlock(&image_lock);
			return kept[i].data;
		}
	}
	nx = kalloc_type(struct apfs_nx, Z_WAITOK | Z_ZERO);
	vol = kalloc_type(struct apfs_vol, Z_WAITOK | Z_ZERO);
	if (nx == NULL || vol == NULL) {
		goto out;
	}
	if (apfs_nx_open(nx, &dev) != 0) {
		kfree_type(struct apfs_nx, nx);
		nx = NULL;
		goto out;
	}
	error = ENOENT;
	for (uint32_t v = 0; v < APFS_NX_MAX_FILE_SYSTEMS && error != 0; v++) {
		if (nx->fs_oid[v] != 0 && apfs_vol_open(nx, v, vol) == 0) {
			error = apfs_path_lookup(vol, path, &id, &dt);
		}
	}
	if (error == 0) {
		error = apfs_inode_get(vol, id, &ino);
	}
	if (error == 0 && (ino.mode & APFS_S_IFMT) != APFS_S_IFREG) {
		error = EISDIR;
	}
	if (error == 0) {
		error = apfs_inode_size(vol, &ino, &fsize);
	}
	if (error == 0 && (fsize == 0 || fsize > 256 * 1024 * 1024)) {
		error = EFBIG;
	}
	if (error == 0) {
		uint64_t addr = 0;

		/* in one piece as it is: where it lies, no copy */
		if (apfs_file_in_place(vol, &ino, &addr) == 0 && addr <= length / nx->block_size &&
		    fsize <= length - addr * nx->block_size) {
			apfs_nx_close(nx);
			*size = fsize;
			data = __DECONST(uint8_t *, base) + addr * nx->block_size;
			goto out;
		}
		if (i == sizeof(kept) / sizeof(kept[0])) {
			printf("annibale_image: %s of /dev/md%d: kept %lu files already, no room for a copy of another\n", path, disk,
			    (unsigned long)i);
			error = ENOSPC;
		}
	}
	if (error == 0) {
		data = kalloc_data((vm_size_t)fsize, Z_WAITOK);
		error = data == NULL ? ENOMEM : 0;
	}
	memset(&cf, 0, sizeof(cf));
	cf.held = APFS_NO_PIECE;
	while (error == 0 && off < fsize) {
		size_t got = 0;

		error = apfs_read_file(vol, &ino, &cf, off, data + off, (size_t)(fsize - off), &got);
		if (error == 0 && got == 0) {
			error = EIO;
		}
		off += got;
	}
	apfs_cfile_fini(&cf);
	apfs_nx_close(nx);
	if (error == 0) {
		kept[i].disk = disk;
		strlcpy(kept[i].path, path, sizeof(kept[i].path));
		kept[i].size = fsize;
		kept[i].data = data;            /* (last: a reader of the table sees all of it or none) */
		*size = fsize;
	} else if (data != NULL) {
		kfree_data(data, (vm_size_t)fsize);
		data = NULL;
	}
out:
	lck_mtx_unlock(&image_lock);
	if (vol != NULL) {
		kfree_type(struct apfs_vol, vol);
	}
	if (nx != NULL) {
		kfree_type(struct apfs_nx, nx);
	}
	return data;
}

const uint8_t *
annibale_image_file(const char *dir, const char *name, uint64_t *size, int *disk_out)
{
	for (int disk = 1; disk >= 0; disk--) {
		vm_offset_t base = 0;
		uint64_t length = 0;
		const uint8_t *data;
		dev_t dev = mdevlookup(disk);

		if (dev == (dev_t)-1 || mdevgetkernelrange(dev, &base, &length) != 0) {
			continue;
		}
		data = apfs_file(disk, (const uint8_t *)base, length, dir, name, size);
		if (data != NULL) {
			if (disk_out != NULL) {
				*disk_out = disk;
			}
			return data;
		}
	}

	/* FirmwarePack: the loader read the phone's own FAT16 modem_a/bluetooth_a
	 * firmware (K90 v0.2.8 reader moved to the loader) and names it in
	 * /chosen/memory-map.  A RAM disk fw/ file still wins above. */
	if (dir != NULL && name != NULL && strcmp(dir, "fw") == 0) {
		char fp_path[160];
		uint64_t fp_size = 0;
		snprintf(fp_path, sizeof(fp_path), "%s", name);
		const uint8_t *fp_data = annibale_fwpack_get(fp_path, &fp_size);
		if (fp_data != NULL) {
			if (size != NULL) *size = fp_size;
			if (disk_out != NULL) *disk_out = -2;
			return fp_data;
		}
	}

	/*
	 * Stage 1: firmware not in the RAM disk's fw/ comes from the phone's own
	 * modem_a partition (FAT16, image/NAME), read by the K90 v0.2.8 streaming
	 * reader.  This keeps amss20.bin and the other Wi-Fi firmware out of the
	 * 55 MiB XNUP payload.  Only "fw/" is looked up here.
	 */
	if (dir != NULL && name != NULL && strcmp(dir, "fw") == 0) {
		uint64_t fsize = 0, got = 0;
		uint8_t *data = NULL;
		unsigned i;

		lck_mtx_lock(&image_lock);
		for (i = 0; i < sizeof(kept) / sizeof(kept[0]) && kept[i].data != NULL; i++) {
			if (kept[i].disk == -1 && strcmp(kept[i].path, name) == 0) {
				*size = kept[i].size;
				lck_mtx_unlock(&image_lock);
				return kept[i].data;
			}
		}
		lck_mtx_unlock(&image_lock);

		/* size probe: dst_buf NULL, dst_cap 0 (as annibale_tftp.inc does). */
		if (i < sizeof(kept) / sizeof(kept[0]) &&
		    annibale_ufs_fat16_fw_read(name, &fsize, NULL, 0) &&
		    fsize > 0 && fsize <= (256ull << 20)) {
			data = kalloc_data((vm_size_t)fsize, Z_WAITOK | Z_ZERO);
			if (data != NULL) {
				if (annibale_ufs_fat16_fw_read(name, &got, data, fsize) && got == fsize) {
					lck_mtx_lock(&image_lock);
					kept[i].disk = -1;       /* -1 marks a UFS-sourced file */
					strlcpy(kept[i].path, name, sizeof(kept[i].path));
					kept[i].size = fsize;
					kept[i].data = data;     /* last: publish only once complete */
					lck_mtx_unlock(&image_lock);
					*size = fsize;
					if (disk_out != NULL) {
						*disk_out = -1;
					}
					printf("annibale_image: %s: %llu bytes from modem_a (UFS FAT16)\n",
					    name, (unsigned long long)fsize);
					return data;
				}
				kfree_data(data, (vm_size_t)fsize);
			}
		}
	}
	return NULL;
}
