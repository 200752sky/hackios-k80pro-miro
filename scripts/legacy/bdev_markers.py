from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/bsd/kern/bsd_stubs.c')
s = p.read_text()
# add extern marker near top (after includes)
import re
a = 'bdevsw_add(int index, const struct bdevsw * bsw)' + chr(10) + '{' + chr(10)
assert a in s, 'bdevsw_add body anchor'
ins = ('\textern volatile const char *native_source_storage_marker;' + chr(10) +
       '\tif (native_source_storage_marker) native_source_storage_marker = "k:bdev-in";' + chr(10))
s = s.replace(a, a + ins, 1)
# exit marker before return
b = ('\tlck_mtx_unlock(&devsw_lock_list_mtx);' + chr(10) +
     '\treturn index;' + chr(10) + '}' + chr(10) + '/*' + chr(10) + ' *\tif the slot has the same bsw, then remove')
assert b in s, 'bdevsw_add exit anchor'
bnew = ('\tlck_mtx_unlock(&devsw_lock_list_mtx);' + chr(10) +
        '\tif (native_source_storage_marker) native_source_storage_marker = "k:bdev-out";' + chr(10) +
        '\treturn index;' + chr(10) + '}' + chr(10) + '/*' + chr(10) + ' *\tif the slot has the same bsw, then remove')
s = s.replace(b, bnew, 1)
# cdevsw_add_with_bdev
c = 'cdevsw_add_with_bdev(int index, const struct cdevsw * csw, int bdev)' + chr(10) + '{' + chr(10)
assert c in s, 'cdev body anchor'
ins2 = ('\textern volatile const char *native_source_storage_marker;' + chr(10) +
        '\tif (native_source_storage_marker) native_source_storage_marker = "k:cdev-in";' + chr(10))
s = s.replace(c, c + ins2, 1)
p.write_text(s)
print('bdev/cdev entry markers added')