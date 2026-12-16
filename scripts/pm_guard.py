from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSMetaClass.cpp')
s = p.read_text()
a = '\t\t\t\tconst OSMetaClass * me = sStalled->classes[i];' + chr(10)
assert a in s, 'first pass me anchor'
if 'if (!me) continue;' not in s:
    s = s.replace(a, a + '\t\t\t\tif (!me) continue;' + chr(10), 1)
b = '\t\t\t\t\tOSMetaClass * me = sStalled->classes[i];'
if b not in s:
    b = '\t\t\t\tOSMetaClass * me = sStalled->classes[i];'
assert b in s, 'second pass me anchor'
if s.count('if (!me) continue;') < 2:
    s = s.replace(b, b + chr(10) + '\t\t\t\tif (!me) continue;', 1) if b.startswith('\t\t\t\tOSMetaClass') else s.replace(b, b + chr(10) + '\t\t\t\t\tif (!me) continue;', 1)
p.write_text(s)
print('postModLoad null guards added')