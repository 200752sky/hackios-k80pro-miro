p = '/home/g12233/mu-silicium-miro/Platforms/Xiaomi/miroPkg/miro.dsc'
s = open(p).read()
if 'MiroProgressDxe' not in s:
    marker = '[Components]'
    i = s.find(marker) + len(marker)
    s = s[:i] + chr(10) + '  miroPkg/Drivers/MiroProgressDxe/MiroProgressDxe.inf' + s[i:]
    open(p,'w').write(s)
    print('component added')
else:
    print('already')
print(s[s.find('[Components]'):s.find('[Components]')+260])