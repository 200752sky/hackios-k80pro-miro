#!/usr/bin/env python3
import os, re
D = '/home/g12233/mu-silicium-miro/Platforms/Xiaomi/miroPkg'
# text files to rename inside
for root, dirs, files in os.walk(D):
    for f in files:
        if not f.endswith(('.dsc', '.dec', '.fdf', '.inc', '.py', '.txt', '.md', '.h', '.c')): continue
        p = os.path.join(root, f)
        try: s = open(p, encoding='utf-8', errors='replace').read()
        except Exception: continue
        if 'annibale' not in s: continue
        s = s.replace('annibalePkg', 'miroPkg').replace('annibale', 'miro')
        open(p, 'w', encoding='utf-8').write(s)
        print('renamed in', os.path.relpath(p, D))
# RAW.inc: vendor binaries stay under Binaries/annibale (K90 device binaries are all we have)
p = D + '/Include/RAW.inc'
s = open(p, encoding='utf-8').read().replace('Binaries/miro/', 'Binaries/annibale/')
open(p, 'w', encoding='utf-8').write(s)
print('RAW.inc vendor refs restored to Binaries/annibale')
# DSC identity fix
p = D + '/miro.dsc'
s = open(p, encoding='utf-8').read()
s = re.sub(r'^  PLATFORM_NAME\s+= .*$', '  PLATFORM_NAME                  = miro', s, count=1, flags=re.M)
s = re.sub(r'PcdSmbiosSystemRetailModel\|"[^"]*"', 'PcdSmbiosSystemRetailModel|"miro"', s, count=1)
s = re.sub(r'PcdSmbiosSystemModel\|"[^"]*"', 'PcdSmbiosSystemModel|"K80 Pro"', s, count=1)
open(p, 'w', encoding='utf-8').write(s)
print('DSC identity:', [l for l in s.splitlines() if 'PLATFORM_NAME' in l])
print('files:', sorted(os.listdir(D)))