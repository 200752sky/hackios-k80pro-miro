#!/usr/bin/env python3
import os, re, glob
M = '/home/g12233/mu-silicium-miro'
PKG = M + '/Platforms/Xiaomi/miroPkg'
MIRO = M + '/Binaries/miro'
EXT = '/mnt/g/ios26/device/miro_uefi_drivers'
have = {f[:-4].upper() for f in os.listdir(EXT) if f.endswith('.efi')}
print('miro driver guids', len(have))
def inf_guid(rel):
    p = os.path.join(MIRO, rel) if not rel.startswith('Binaries/miro') else os.path.join(M, rel)
    if not os.path.isfile(p): return None
    s = open(p, encoding='utf-8', errors='replace').read()
    m = re.search(r'FILE_GUID\s*=\s*([0-9A-Fa-f-]{36})', s)
    return m.group(1).upper() if m else None

files = glob.glob(PKG + '/Include/*.inc') + [PKG + '/miro.fdf', PKG + '/miro.dsc']
total = dropped = 0
for p in files:
    lines = open(p, encoding='utf-8', errors='replace').read().splitlines()
    out = []
    for line in lines:
        m = re.match(r'^(\s*)INF\s+(Binaries/miro/[^\s]+)\s*$', line)
        if m:
            total += 1
            rel = m.group(2)[len('Binaries/miro/'):]
            g = inf_guid(rel)
            if g is None or g not in have:
                out.append(m.group(1) + '# [miro] not in uefi_a: ' + line.strip())
                dropped += 1
                continue
        out.append(line)
    open(p, 'w', encoding='utf-8').write('\n'.join(out) + '\n')
print('INF lines scanned', total, 'dropped (not in miro uefi_a)', dropped)