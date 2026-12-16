import sys
p = '/home/g12233/mu-silicium-miro/Platforms/Xiaomi/miroPkg/Include/DXE.inc'
s = open(p).read()
if 'MiroProgressDxe' not in s:
    i = s.find('DisplayDxe.inf')
    j = s.find('!endif', i)
    line = chr(10) + '  INF miroPkg/Drivers/MiroProgressDxe/MiroProgressDxe.inf'
    s = s[:j+6] + line + s[j+6:]
    open(p,'w').write(s)
    print('inserted')
else:
    print('already there')
print(s[s.find('DisplayDxe')-80:s.find('DisplayDxe')+420])