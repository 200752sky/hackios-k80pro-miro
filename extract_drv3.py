#!/usr/bin/env python3
"""Extract miro DXE PE32 + DEPEX from uefi_a, replace in Binaries/miro by GUID->INF dir."""
import os, re, shutil, uuid
import uefi_firmware

M = '/home/g12233/mu-silicium-miro'
BIN = M + '/Binaries'
DODGE = BIN + '/dodge'
MIRO = BIN + '/miro'
EXT = '/mnt/g/ios26/device/miro_uefi_drivers'
os.makedirs(EXT, exist_ok=True)

def guid_str(g):
    if isinstance(g, uuid.UUID): return str(g).upper()
    if isinstance(g, (bytes, bytearray)) and len(g) == 16:
        return (f'{int.from_bytes(g[0:4],"little"):08X}-{int.from_bytes(g[4:6],"little"):04X}-'
                f'{int.from_bytes(g[6:8],"little"):04X}-' + g[8:10].hex().upper() + '-' + g[10:16].hex().upper())
    return None

# 1) walk FFS files: guid -> (pe bytes, depex bytes)
blob = open('/mnt/g/ios26/device/uefi_a_extract/loads.bin', 'rb').read()
fw = uefi_firmware.AutoParser(blob).parse()
drivers = {}
def walk(o):
    if type(o).__name__ == 'FirmwareFile' and getattr(o, 'guid', None):
        g = guid_str(o.guid)
        pe = None; depex = None; zlib = None
        for sec in (getattr(o, 'objects', []) or []):
            data = getattr(sec, 'data', None)
            st = getattr(sec, 'type', None)
            if isinstance(data, (bytes, bytearray)) and data[:2] == b'MZ':
                if pe is None: pe = bytes(data)
            elif st == 0x13 and isinstance(data, (bytes, bytearray)):
                depex = bytes(data)
        if pe and g:
            drivers[g] = (pe, depex)
    for c in (getattr(o, 'objects', []) or []):
        walk(c)
walk(fw)
print('drivers extracted', len(drivers))

# save for inspection
for g, (pe, dex) in drivers.items():
    open(f'{EXT}/{g}.efi', 'wb').write(pe)
    if dex: open(f'{EXT}/{g}.depex', 'wb').write(dex)
print('depex present', sum(1 for _, d in drivers.values() if d))
# also keep name mapping from dodge INFs
name_of = {}
for root, dirs, files in os.walk(DODGE):
    for f in files:
        if not f.endswith('.inf'): continue
        s = open(os.path.join(root, f), encoding='utf-8', errors='replace').read()
        gm = re.search(r'FILE_GUID\s*=\s*([0-9A-Fa-f-]{36})', s)
        bm = re.search(r'BASE_NAME\s*=\s*([A-Za-z0-9_]+)', s)
        if gm and bm: name_of[gm.group(1).upper()] = (bm.group(1), os.path.dirname(os.path.join(root, f)), f)
del name_of  # keep for later