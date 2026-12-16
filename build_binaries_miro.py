#!/usr/bin/env python3
"""Build Binaries/miro = dodge tree with miro's own PE32 drivers from uefi_a."""
import os, shutil, re

M = '/home/g12233/mu-silicium-miro'
SRC = M + '/Binaries/dodge'
DST = M + '/Binaries/miro'
EXT = '/mnt/g/ios26/device/miro_uefi_drivers'

if os.path.exists(DST): shutil.rmtree(DST)
print('copying dodge -> miro ...')
shutil.copytree(SRC, DST, symlinks=True)
print('copied')

# map driver name -> dodge .efi paths
paths = {}
for root, dirs, files in os.walk(SRC):
    for f in files:
        if f.endswith('.efi'):
            name = os.path.splitext(f)[0]
            paths.setdefault(name, []).append(os.path.join(root, f))

replaced, kept = 0, 0
for f in os.listdir(EXT):
    if not f.endswith('.efi'): continue
    name = f.split('__')[0]
    data = open(os.path.join(EXT, f), 'rb').read()
    targets = paths.get(name)
    if not targets:
        kept += 1
        continue
    for t in targets:
        rel = os.path.relpath(t, SRC)
        open(os.path.join(DST, rel), 'wb').write(data)
        replaced += 1
print(f'binaries replaced: {replaced}, unmatched extracted: {kept}')

# point miroPkg at Binaries/miro
PKG = M + '/Platforms/Xiaomi/miroPkg'
changed = 0
for root, dirs, files in os.walk(PKG):
    for f in files:
        if not f.endswith(('.inc', '.dsc', '.fdf', '.dec', '.inf')): continue
        p = os.path.join(root, f)
        s = open(p, encoding='utf-8', errors='replace').read()
        if 'Binaries/annibale' in s:
            open(p, 'w', encoding='utf-8').write(s.replace('Binaries/annibale', 'Binaries/miro'))
            changed += 1
print('miroPkg files switched to Binaries/miro:', changed)
# raw files: add our panel xml to miro's RawFiles too (vendor DisplayDxe scans its own device dir)
raw = DST + '/RawFiles'
if os.path.isdir(raw):
    shutil.copyfile('/mnt/g/ios26/device/miro-panel-120hz.xml', raw + '/Panel_miro_o11u_42_02_0b_dsc_cmd.xml')
    print('panel xml added to Binaries/miro/RawFiles')
print('BINARIES_MIRO_OK')