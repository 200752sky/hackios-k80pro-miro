from pathlib import Path
T='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work'
p = Path(T + '/bsd/kern/bsd_init.c')
s = p.read_text()
# revert thread spawn to after vfsinit
block = ('\t/* miro: start source storage AFTER IOKit autoconf; its kext start needs the' + chr(10) +
         '\t * IOKit bootstrap and the root mount loop below waits/retries for the device. */' + chr(10) +
         '\t/* miro: start the source storage runtime on its own thread; the root mount loop' + chr(10) +
         '\t * below keeps retrying while the kext machinery and the UFS device come up. */' + chr(10) +
         '\t{' + chr(10) +
         '\t\textern void native_source_storage_start(void) __attribute__((weak_import));' + chr(10) +
         '\t\tthread_t miro_srcstor = THREAD_NULL;' + chr(10) +
         '\t\tif (&native_source_storage_start &&' + chr(10) +
         '\t\t    kernel_thread_start(miro_srcstor_thread, NULL, &miro_srcstor) == KERN_SUCCESS) {' + chr(10) +
         '\t\t\tthread_deallocate(miro_srcstor);' + chr(10) +
         '\t\t}' + chr(10) +
         '\t}' + chr(10))
assert block in s, 'moved block missing'
s = s.replace(block, '', 1)
v = '\tvfsinit();' + chr(10)
assert v in s, 'vfsinit anchor'
orig = (v +
  '\t/* miro: start the source storage runtime on its own thread; the root mount loop' + chr(10) +
  '\t * below keeps retrying while the kext machinery and the UFS device come up. */' + chr(10) +
  '\t{' + chr(10) +
  '\t\textern void native_source_storage_start(void) __attribute__((weak_import));' + chr(10) +
  '\t\tthread_t miro_srcstor = THREAD_NULL;' + chr(10) +
  '\t\tif (&native_source_storage_start &&' + chr(10) +
  '\t\t    kernel_thread_start(miro_srcstor_thread, NULL, &miro_srcstor) == KERN_SUCCESS) {' + chr(10) +
  '\t\t\tthread_deallocate(miro_srcstor);' + chr(10) +
  '\t\t}' + chr(10) +
  '\t}' + chr(10))
s = s.replace(v, orig, 1)
# add MIRO9 markers inside bsd_autoconf
a = '\tkminit();' + chr(10)
assert a in s, 'kminit anchor'
s = s.replace(a, '\tboot_progress_log("MIRO9: autoconf enter");' + chr(10) + '\tkminit();' + chr(10) + '\tboot_progress_log("MIRO9: kminit done");', 1)
b = '\tkern_return_t result = IOKitBSDInit();' + chr(10)
assert b in s, 'iokitbsdinit anchor'
s = s.replace(b, '\tboot_progress_log("MIRO9: pseudo done");' + chr(10) + '\tkern_return_t result = IOKitBSDInit();' + chr(10) + '\tboot_progress_log("MIRO9: iokitbsdinit done");', 1)
p.write_text(s)
print('thread reverted; MIRO9 autoconf markers added')