from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSMetaClass.cpp')
s = p.read_text()
a = '\tif (!(kIOTracking & gIOKitDebug)) {\n\t\t*inZone  = zone_create(zone_name, inClassSize,'
assert a in s, 'zone ctor anchor'
old = ('\tif (!(kIOTracking & gIOKitDebug)) {' + chr(10) +
       '\t\t*inZone  = zone_create(zone_name, inClassSize,')
new = ('\tmiro_mc_stage("k:mc-z");' + chr(10) +
       '\tif (!(kIOTracking & gIOKitDebug)) {' + chr(10) +
       '\t\t*inZone  = zone_create(zone_name, inClassSize,')
s = s.replace(old, new, 1)
# after zone_create call block: find the closing of if and add marker after
b = '\t\t*inZone  = zone_create(zone_name, inClassSize,' 
p.write_text(s)
print('zone marker before zone_create added')