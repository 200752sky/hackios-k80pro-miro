from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/bsd/kern/bsd_init.c')
s = p.read_text()
# a) disable DEV probe calls
old = ('#if DEVELOPMENT || DEBUG' + chr(10) + '\tnative_apfs_load_probe();' + chr(10) + '\tnative_mobile_graphics_load_probe();' + chr(10) + '\tnative_iogpu_load_probe();' + chr(10))
assert old in s, 'DEV probe block missing'
new = ('#if DEVELOPMENT || DEBUG' + chr(10) +
       '\t/* miro: these probe loads hang the boot in the bring-up kernel; disabled. */' + chr(10))
s = s.replace(old, new, 1)
# b) remove async thread spawn block
block = ('\t/* miro: start the source storage runtime on its own thread; the root mount loop' + chr(10) +
         '\t * below keeps retrying while the kext machinery and the UFS device come up. */' + chr(10) +
         '\t{' + chr(10) +
         '\t\textern void native_source_storage_start(void) __attribute__((weak_import));' + chr(10) +
         '\t\tthread_t miro_srcstor = THREAD_NULL;' + chr(10) +
         '\t\tif (&native_source_storage_start &&' + chr(10) +
         '\t\t    kernel_thread_start(miro_srcstor_thread, NULL, &miro_srcstor) == KERN_SUCCESS) {' + chr(10) +
         '\t\t\tthread_deallocate(miro_srcstor);' + chr(10) +
         '\t\t}' + chr(10) +
         '\t}' + chr(10))
assert block in s, 'thread block missing'
s = s.replace(block, '', 1)
# c) insert synchronous source storage start before root mount loop
anchor = '\t/* Mount the root file system. */' + chr(10) + '\twhile (TRUE) {' + chr(10)
assert anchor in s, 'mount loop anchor missing'
ins = ('\t/* miro: start source storage synchronously here: IOKit autoconf and every other' + chr(10) +
       '\t * BSD init step have completed, and the root mount needs the block device. */' + chr(10) +
       '\textern void native_source_storage_start(void) __attribute__((weak_import));' + chr(10) +
       '\tif (&native_source_storage_start) {' + chr(10) +
       '\t\tnative_source_storage_start();' + chr(10) +
       '\t}' + chr(10) + chr(10) + anchor)
s = s.replace(anchor, ins, 1)
p.write_text(s)
print('DEV probes disabled; sync storage start before root mount')