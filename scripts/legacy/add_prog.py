import re
p = '/home/g12233/mu-silicium-miro/Platforms/Xiaomi/miroPkg/Include/DXE.inc'
s = open(p).read()
if 'MiroProgressDxe' not in s:
    marker = 'inf/DisplayDxe/DisplayDxe.inf'
    idx = s.find('!endif', s.find(marker))
    assert idx > 0
    insert = '
  INF miroPkg/Drivers/MiroProgressDxe/MiroProgressDxe.inf'
    s = s[:idx+len('!endif')] + insert + s[idx+len('!endif'):]
    open(p,'w').write(s)
    print('inserted')
else:
    print('already present')
print(open(p).read()[s.find('DisplayDxe')-100:s.find('DisplayDxe')+400] if False else '')
# show snippet around
s2 = open(p).read()
i = s2.find('MiroProgressDxe')
print(s2[max(0,i-300):i+120])