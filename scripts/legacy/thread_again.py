from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/bsd/kern/bsd_init.c')
s = p.read_text()
# remove synchronous start block
sync = ('\t/* miro: start source storage synchronously here: IOKit autoconf and every other' + chr(10) +
        '\t * BSD init step have completed, and the root mount needs the block device. */' + chr(10) +
        '\textern void native_source_storage_start(void) __attribute__((weak_import));' + chr(10) +
        '\tif (&native_source_storage_start) {' + chr(10) +
        '\t\tnative_source_storage_start();' + chr(10) +
        '\t}' + chr(10) + chr(10))
assert sync in s, 'sync block missing'
s = s.replace(sync, '', 1)
# spawn thread after vfsinit again
v = '\tvfsinit();' + chr(10)
assert v in s, 'vfsinit anchor'
block = (v +
  '\t/* miro: start source storage on its own thread; bsd_init keeps going and the root' + chr(10) +
  '\t * mount loop retries while the kext stack and the UFS device come up. */' + chr(10) +
  '\t{' + chr(10) +
  '\t\textern void native_source_storage_start(void) __attribute__((weak_import));' + chr(10) +
  '\t\tthread_t miro_srcstor = THREAD_NULL;' + chr(10) +
  '\t\tif (&native_source_storage_start &&' + chr(10) +
  '\t\t    kernel_thread_start(miro_srcstor_thread, NULL, &miro_srcstor) == KERN_SUCCESS) {' + chr(10) +
  '\t\t\tthread_deallocate(miro_srcstor);' + chr(10) +
  '\t\t}' + chr(10) +
  '\t}' + chr(10))
s = s.replace(v, block, 1)
p.write_text(s)
print('sync start replaced with thread spawn')