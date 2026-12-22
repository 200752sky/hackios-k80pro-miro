from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSMetaClass.cpp')
lines = p.read_text().split(chr(10))
out = []
added = 0
for ln in lines:
    out.append(ln)
    st = ln.strip()
    if st == 'const OSMetaClass * me = sStalled->classes[i];' or st == 'OSMetaClass * me = sStalled->classes[i];':
        indent = ln[:len(ln)-len(ln.lstrip())]
        out.append(indent + 'if (!me) continue;')
        added += 1
p.write_text(chr(10).join(out))
print('guards added', added)