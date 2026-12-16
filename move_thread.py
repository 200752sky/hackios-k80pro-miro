from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/bsd/kern/bsd_init.c')
s = p.read_text()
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
anchor = '\tbsd_init_kprintf("calling bsd_autoconf\\n");' + chr(10) + '\tbsd_autoconf();' + chr(10)
assert anchor in s, 'autoconf anchor missing'
newblock = (anchor + chr(10) +
  '\t/* miro: start source storage AFTER IOKit autoconf; its kext start needs the' + chr(10) +
  '\t * IOKit bootstrap and the root mount loop below waits/retries for the device. */' + chr(10) +
  block)
s = s.replace(anchor, newblock, 1)
p.write_text(s)
print('source storage thread moved after bsd_autoconf')