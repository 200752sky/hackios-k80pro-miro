#!/usr/bin/env python3
import os, re, uuid
import uefi_firmware

BLOB = '/mnt/g/ios26/device/uefi_a_extract/loads.bin'
BIN = '/home/g12233/mu-silicium-miro/Binaries/dodge'
OUT = '/mnt/g/ios26/device/miro_uefi_drivers'
os.makedirs(OUT, exist_ok=True)

def fmt_guid(g):
    if isinstance(g, uuid.UUID): return str(g).upper()
    if isinstance(g, (bytes, bytearray)):
        if len(g) != 16: return None
        d1, d2, d3 = int.from_bytes(g[0:4],'little'), int.from_bytes(g[4:6],'little'), int.from_bytes(g[6:8],'little')
        return f'{d1:08X}-{d2:04X}-{d3:04X}-' + g[8:10].hex().upper() + '-' + g[10:16].hex().upper()
    s = str(g)
    if re.fullmatch(r'[0-9A-Fa-f-]{36}', s): return s.upper()
    return None

infmap = {}
for root, dirs, files in os.walk(BIN):
    for f in files:
        if not f.endswith('.inf'): continue
        p = os.path.join(root, f)
        try: s = open(p, encoding='utf-8', errors='replace').read()
        except Exception: continue
        g = re.search(r'FILE_GUID\s*=\s*([0-9A-Fa-f-]{36})', s)
        b = re.search(r'BASE_NAME\s*=\s*([A-Za-z0-9_]+)', s)
        if g and b: infmap[g.group(1).upper()] = (b.group(1), p)
print('dodge inf map', len(infmap))

fw = uefi_firmware.AutoParser(open(BLOB,'rb').read()).parse()
found = []
def walk(obj):
    data = getattr(obj, 'data', None)
    if isinstance(data, (bytes, bytearray)) and data[:2] == b'MZ':
        g = fmt_guid(getattr(obj, 'guid', None))
        if g is None:
            # try parent chain
            pass
        found.append((g, bytes(data)))
    for child in getattr(obj, 'objects', []) or []: walk(child)
walk(fw)
print('PE32 found', len(found))
matched = 0
for i, (guid, pe) in enumerate(found):
    name = None
    if guid and guid in infmap:
        name = infmap[guid][0]; matched += 1
    fname = f'{(name or "unknown_%02d" % i)}__{guid or "noguid"}.efi'
    open(os.path.join(OUT, fname), 'wb').write(pe)
print('matched to dodge names', matched, '/', len(found))
for f in sorted(os.listdir(OUT))[:20]: print(' ', f)