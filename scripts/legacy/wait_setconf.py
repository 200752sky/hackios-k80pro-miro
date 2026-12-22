from pathlib import Path
# 1) export root sequence counter from BootProgress
p = Path('/home/g12233/miroboard-main/drivers/BootProgress/BootProgress.c')
s = p.read_text()
anchor = 'void boot_progress_root(const char *stage, const char *detail, uint64_t value)'
assert anchor in s, 'root fn anchor'
if 'unsigned boot_progress_root_count(void)' not in s:
    s = s.replace(anchor, 'unsigned boot_progress_root_count(void)' + chr(10) + '{' + chr(10) + '    return root_sequence;' + chr(10) + '}' + chr(10) + chr(10) + anchor, 1)
p.write_text(s)
print('boot_progress_root_count exported')
# 2) SourceStorage waits for setconf before loading kexts
q = Path('/home/g12233/miroboard-main/package/SourceStorage.cpp')
t = q.read_text()
a = '    attempted = true;' + chr(10)
assert a in t, 'attempted anchor'
if 'boot_progress_root_count' not in t:
    t = t.replace('extern "C" void boot_progress_iotest(const char *);', 'extern "C" void boot_progress_iotest(const char *);' + chr(10) + 'extern "C" unsigned boot_progress_root_count(void);', 1)
    wait = (a +
      '    /* miro: wait until bsd_init enters setconf and blocks waiting for the root' + chr(10) +
      '     * service, so the main thread holds no IOKit/kext/devsw locks while this thread' + chr(10) +
      '     * starts IOStorageFamily. */' + chr(10) +
      '    for (unsigned spins = 0; spins < 600 && boot_progress_root_count() == 0; spins++) {' + chr(10) +
      '        IODelay(1000);' + chr(10) +
      '    }' + chr(10))
    t = t.replace(a, wait, 1)
q.write_text(t)
print('SourceStorage waits for setconf')