from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSKext.cpp')
s = p.read_text()
old = ('volatile unsigned long long miro_io_start_addr;' + chr(10) +
       'volatile unsigned long long miro_io_kmod_addr;')
new = ('extern "C" {' + chr(10) +
       'volatile unsigned long long miro_io_start_addr;' + chr(10) +
       'volatile unsigned long long miro_io_kmod_addr;' + chr(10) +
       '}')
assert old in s, 'io globals decl'
s = s.replace(old, new, 1)
p.write_text(s)
print('io globals now C linkage')