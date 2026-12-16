from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSKext.cpp')
s = p.read_text()
a = '\t\tresult = startfunc(kmod_info, kmodStartData);'
assert a in s, 'startfunc call anchor'
ins = ('\t\tif (strcmp(getIdentifierCString(), "com.apple.iokit.IOStorageFamily") == 0) {' + chr(10) +
       '\t\t\tmiro_kext_stage(getIdentifierCString(), "k:start-call");' + chr(10) +
       '\t\t\tprintf("MIROK: io start=0x%llx kmod=0x%llx\\n",' + chr(10) +
       '\t\t\t    (unsigned long long)(uintptr_t)startfunc,' + chr(10) +
       '\t\t\t    (unsigned long long)(uintptr_t)kmod_info);' + chr(10) +
       '\t\t}' + chr(10) + a)
s = s.replace(a, ins, 1)
p.write_text(s)
print('IO startfunc address print added')