from pathlib import Path
# 1) store IOStorageFamily start address in a global
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSKext.cpp')
s = p.read_text()
anchor = 'extern "C" volatile const char *native_source_storage_marker;'
assert anchor in s, 'marker decl anchor'
s = s.replace(anchor, anchor + chr(10) + 'volatile unsigned long long miro_io_start_addr;' + chr(10) + 'volatile unsigned long long miro_io_kmod_addr;', 1)
a = '\t\t\tmiro_kext_stage(getIdentifierCString(), "k:start-call");'
assert a in s, 'start-call anchor'
s = s.replace(a, a + chr(10) + '\t\t\tmiro_io_start_addr = (unsigned long long)(uintptr_t)startfunc;' + chr(10) + '\t\t\tmiro_io_kmod_addr = (unsigned long long)(uintptr_t)kmod_info;', 1)
p.write_text(s)
print('io start globals added')
# 2) print in diag page
q = Path('/home/g12233/miroboard-main/drivers/BootProgress/BootProgress.c')
t = q.read_text()
anchor2 = '    {' + chr(10) + '        extern const char *ramoops_log_status(void) __attribute__((weak_import));'
assert anchor2 in t, 'diag anchor'
ins = ('    {' + chr(10) +
       '        extern volatile unsigned long long miro_io_start_addr __attribute__((weak));' + chr(10) +
       '        extern volatile unsigned long long miro_io_kmod_addr __attribute__((weak));' + chr(10) +
       '        if (&miro_io_start_addr && miro_io_start_addr) {' + chr(10) +
       '            char ib[72]; snprintf(ib, sizeof(ib), "iostart 0x%llx kmod 0x%llx", (unsigned long long)miro_io_start_addr, (unsigned long long)(&miro_io_kmod_addr ? miro_io_kmod_addr : 0));' + chr(10) +
       '            text_raw(ib); putc_raw(\'\\n\');' + chr(10) +
       '        }' + chr(10) +
       '    }' + chr(10))
t = t.replace(anchor2, ins + anchor2, 1)
q.write_text(t)
print('diag prints io start address')