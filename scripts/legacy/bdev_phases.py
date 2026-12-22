from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/bsd/kern/bsd_stubs.c')
s = p.read_text()
old = ('\tif (native_source_storage_marker) native_source_storage_marker = "k:bdev-in";' + chr(10) +
       '\tlck_mtx_lock_spin(&devsw_lock_list_mtx);' + chr(10) +
       '\tindex = bdevsw_isfree(index);' + chr(10) +
       '\tif (index < 0) {' + chr(10) +
       '\t\tindex = -1;' + chr(10) +
       '\t} else {' + chr(10) +
       '\t\tbdevsw[index] = *bsw;' + chr(10) +
       '\t}' + chr(10) +
       '\tlck_mtx_unlock(&devsw_lock_list_mtx);' + chr(10))
assert old in s, 'bdevsw_add body anchor'
new = ('\tif (native_source_storage_marker) native_source_storage_marker = "k:bdev-1";' + chr(10) +
       '\tlck_mtx_lock_spin(&devsw_lock_list_mtx);' + chr(10) +
       '\tif (native_source_storage_marker) native_source_storage_marker = "k:bdev-2";' + chr(10) +
       '\tindex = bdevsw_isfree(index);' + chr(10) +
       '\tif (native_source_storage_marker) native_source_storage_marker = "k:bdev-3";' + chr(10) +
       '\tif (index < 0) {' + chr(10) +
       '\t\tindex = -1;' + chr(10) +
       '\t} else {' + chr(10) +
       '\t\tbdevsw[index] = *bsw;' + chr(10) +
       '\t}' + chr(10) +
       '\tif (native_source_storage_marker) native_source_storage_marker = "k:bdev-4";' + chr(10) +
       '\tlck_mtx_unlock(&devsw_lock_list_mtx);' + chr(10))
s = s.replace(old, new, 1)
p.write_text(s)
print('bdevsw_add phase markers added')