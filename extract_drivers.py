#!/usr/bin/env python3
import os, re, struct
import uefi_firmware

BLOB = '/mnt/g/ios26/device/uefi_a_extract/loads.bin'
BIN = '/home/g12233/mu-silicium-miro/Binaries/dodge'
OUT = '/mnt/g/ios26/device/miro_uefi_drivers'
os.makedirs(OUT, exist_ok=True)

# dodge INF map: FILE_GUID -> BASE_NAME
infmap = {}
for root, dirs, files in os.walk(BIN):
    for f in files:
        if f.endswith('.inf'):
            try: s = open(os.path.join(root, f), encoding='utf-8', errors='replace').read()
            except Exception: continue
            g = re.search(r'FILE_GUID\s*=\s*([0-9A-Fa-f-]{36})', s)
            b = re.search(r'BASE_NAME\s*=\s*([A-Za-z0-9_]+)', s)
            d = re.search(r'DXE_DEPEX\|([^|]+)\|', s)
            if g and b:
                infmap[g.group(1).upper()] = (b.group(1), os.path.join(root, f), d.group(1) if d else None)
print('dodge inf map', len(infmap))

blob = open(BLOB, 'rb').read()
fw = uefi_firmware.AutoParser(blob).parse()

found = []
def walk(obj, depth=0):
    data = getattr(obj, 'data', None)
    if isinstance(data, (bytes, bytearray)) and data[:2] == b'MZ':
        guid = None
        for parent in (obj, getattr(obj, 'parent', None)):
            if parent is None: continue
            g = getattr(parent, 'guid', None)
            if g: guid = g; break
        found.append((guid, bytes(data)))
    for child in getattr(obj, 'objects', []) or []:
        walk(child, depth+1)
walk(fw)
print('PE32 found', len(found))
matched = 0
for i, (guid, pe) in enumerate(found):
    guid_s = str(guid).upper() if guid else None
    name = None; srcinf = None
    if guid_s in infmap:
        name, srcinf, depex = infmap[guid_s]
        matched += 1
    fname = (name or f'unknown_{i:02d}_{guid_s or ""}') + '.efi'
    open(os.path.join(OUT, fname), 'wb').write(pe)
    print(f'{i:02d} guid={guid_s} name={name} size={len(pe)}')
print('matched', matched, '/', len(found))