import re
p='/home/g12233/mu-silicium-miro/Platforms/Xiaomi/miroPkg/miro.dsc'
s=open(p).read()
s2=s.replace('USE_CUSTOM_DISPLAY_DRIVER      = 1','USE_CUSTOM_DISPLAY_DRIVER      = 0')
assert s2!=s
open(p,'w').write(s2)
print('set USE_CUSTOM_DISPLAY_DRIVER=0')
