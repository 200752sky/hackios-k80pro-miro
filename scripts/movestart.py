from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/bsd/kern/bsd_init.c')
s = p.read_text()
block = ('	/* miro: the optional source storage runtime registers after the IOKit bootstrap. */' + chr(10) +
         '	extern void native_source_storage_start(void) __attribute__((weak_import));' + chr(10) +
         '	if (&native_source_storage_start) {' + chr(10) +
         '		native_source_storage_start();' + chr(10) +
         '	}' + chr(10))
assert block in s, 'storage block missing'
s = s.replace(block, '', 1)
anchor = '	/* Mount the root file system. */' + chr(10) + '	while (TRUE) {' + chr(10)
assert anchor in s, 'mount anchor missing'
new = ('	/* miro: the source storage runtime starts here, when IOKit and the kext' + chr(10) +
       '	 * machinery are ready; it must run before setconf() picks the root device. */' + chr(10) +
       '	extern void native_source_storage_start(void) __attribute__((weak_import));' + chr(10) +
       '	if (&native_source_storage_start) {' + chr(10) +
       '		native_source_storage_start();' + chr(10) +
       '	}' + chr(10) + chr(10) + anchor)
s = s.replace(anchor, new, 1)
p.write_text(s)
print('source storage call moved before root mount')