from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSKext.cpp')
s = p.read_text()
si = s.index('OSKext::start(bool startDependenciesFlag)')
anchor = s.index('\tcount = getNumDependencies();', si)
# insert marker on its own line before
if 'k:start-deps' not in s[si:si+4000]:
    s = s[:anchor] + '\tmiro_kext_stage(getIdentifierCString(), "k:start-deps");' + chr(10) + s[anchor:]
    p.write_text(s)
    print('k:start-deps marker inserted in start')
else:
    print('marker already present')