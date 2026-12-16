#!/usr/bin/env python3
import re, uuid
p = '/home/g12233/mu-silicium-miro/Platforms/Xiaomi/miroPkg/miro.dsc'
s = open(p, encoding='utf-8').read()
def rsub(pat, repl, count=1):
    global s
    s2, n = re.subn(pat, repl, s, count=count, flags=re.M)
    assert n >= 1, pat
    s = s2
rsub(r'^  PLATFORM_GUID\s+= .*$', '  PLATFORM_GUID                  = ' + str(uuid.uuid4()).upper())
rsub(r'^  OUTPUT_DIRECTORY\s+= .*$', '  OUTPUT_DIRECTORY               = Build/miroPkg')
rsub(r'^  USE_CUSTOM_DISPLAY_DRIVER\s+= .*$', '  USE_CUSTOM_DISPLAY_DRIVER      = 1')
rsub(r'PcdFrameBufferWidth\|\d+', 'PcdFrameBufferWidth|1440')
rsub(r'PcdFrameBufferHeight\|\d+', 'PcdFrameBufferHeight|3200')
rsub(r'PcdSmbiosSystemModel\|"[^"]*"', 'PcdSmbiosSystemModel|"K80 Pro"')
rsub(r'PcdSmbiosSystemRetailSku\|"[^"]*"', 'PcdSmbiosSystemRetailSku|"24117RK2C"')
rsub(r'PcdSmbiosSystemBoardModel\|"[^"]*"', 'PcdSmbiosSystemBoardModel|"miro"')
open(p, 'w', encoding='utf-8').write(s)
print('miro.dsc updated')
print('--- key lines:')
for l in s.splitlines():
    if any(k in l for k in ('PLATFORM_NAME', 'PLATFORM_GUID', 'OUTPUT_DIRECTORY', 'USE_CUSTOM_DISPLAY', 'PcdFrameBuffer', 'PcdSmbios')):
        print(l)