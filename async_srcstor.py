from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/bsd/kern/bsd_init.c')
s = p.read_text()
# 1) remove setconf-preamble block
old = ('	/* miro: the source storage runtime starts here, when IOKit and the kext' + chr(10) +
       '	 * machinery are ready; it must run before setconf() picks the root device. */' + chr(10) +
       '	extern void native_source_storage_start(void) __attribute__((weak_import));' + chr(10) +
       '	if (&native_source_storage_start) {' + chr(10) +
       '		native_source_storage_start();' + chr(10) +
       '	}' + chr(10) + chr(10))
assert old in s, 'preamble block missing'
s = s.replace(old, '')
# 2) add thread helper before bsd_init
anchor = chr(10) + 'bsd_init(void)' + chr(10)
assert anchor in s, 'bsd_init anchor missing'
helper = (chr(10) +
  'static void' + chr(10) +
  'miro_srcstor_thread(void *arg, wait_result_t wr)' + chr(10) +
  '{' + chr(10) +
  '    (void)arg;' + chr(10) +
  '    (void)wr;' + chr(10) +
  '    extern void native_source_storage_start(void) __attribute__((weak_import));' + chr(10) +
  '    if (&native_source_storage_start) {' + chr(10) +
  '        native_source_storage_start();' + chr(10) +
  '    }' + chr(10) +
  '    thread_terminate(current_thread());' + chr(10) +
  '}' + chr(10) + chr(10))
s = s.replace(anchor, helper + 'bsd_init(void)' + chr(10), 1)
# 3) start thread after vfsinit (reuse original comment position)
v = '	vfsinit();' + chr(10)
assert v in s, 'vfsinit anchor missing'
block = (v +
  '	/* miro: start the source storage runtime on its own thread; the root mount loop' + chr(10) +
  '	 * below keeps retrying while the kext machinery and the UFS device come up. */' + chr(10) +
  '	{' + chr(10) +
  '		extern void native_source_storage_start(void) __attribute__((weak_import));' + chr(10) +
  '		thread_t miro_srcstor = THREAD_NULL;' + chr(10) +
  '		if (&native_source_storage_start &&' + chr(10) +
  '		    kernel_thread_start(miro_srcstor_thread, NULL, &miro_srcstor) == KERN_SUCCESS) {' + chr(10) +
  '			thread_deallocate(miro_srcstor);' + chr(10) +
  '		}' + chr(10) +
  '	}' + chr(10))
s = s.replace(v, block, 1)
p.write_text(s)
print('async source storage thread wired')