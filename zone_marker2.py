from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSMetaClass.cpp')
s = p.read_text()
old = ('\t\t*inZone  = zone_create(zone_name, inClassSize,' + chr(10) +
       '\t\t    (zone_create_flags_t) (ZC_ZFREE_CLEARMEM | zflags));' + chr(10) +
       '\t}' + chr(10))
assert old in s, 'zone create call anchor'
new = old + '\tmiro_mc_stage("k:mc-z2");' + chr(10)
s = s.replace(old, new, 1)
p.write_text(s)
print('zone after marker added')