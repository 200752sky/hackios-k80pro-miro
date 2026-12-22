from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSMetaClass.cpp')
s = p.read_text()
# add x0=this at end of base ctor (after miro_mc_ret?) - place right before closing brace that follows k:mc-d/miro_mc_ret
anchor = '\tmiro_mc_ret();'
assert anchor in s, 'mc ret anchor'
add = (anchor + chr(10) +
       '#if defined(__arm64__)' + chr(10) +
       '\t__asm__ volatile("mov x0, %0" :: "r"(this) : "memory");' + chr(10) +
       '#endif')
s = s.replace(anchor, add, 1)
p.write_text(s)
print('base ctor returns this in x0')