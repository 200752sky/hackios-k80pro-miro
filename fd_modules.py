#!/usr/bin/env python3
import os, re, uuid
import uefi_firmware

M = '/home/g12233/mu-silicium-miro'
OUT = '/mnt/g/ios26/boot26_fd_modules'
os.makedirs(OUT, exist_ok=True)
fd = open('/mnt/g/ios26/boot26_fd.bin','rb').read()

def guid_str(g):
    if isinstance(g, uuid.UUID): return str(g).upper()
    if isinstance(g, (bytes, bytearray)) and len(g) == 16:
        return (f'{int.from_bytes(g[0:4],"little"):08X}-{int.from_bytes(g[4:6],"little"):04X}-'
                f'{int.from_bytes(g[6:8],"little"):04X}-' + g[8:10].hex().upper() + '-' + g[10:16].hex().upper())
    return None

# dodge INF guid->name map (covers annibale/dodge original names)
infmap = {}
for root, dirs, files in os.walk(M + '/Binaries/dodge'):
    for f in files:
        if not f.endswith('.inf'): continue
        p = os.path.join(root, f)
        s = open(p, encoding='utf-8', errors='replace').read()
        gm = re.search(r'FILE_GUID\s*=\s*([0-9A-Fa-f-]{36})', s)
        bm = re.search(r'BASE_NAME\s*=\s*([A-Za-z0-9_]+)', s)
        if gm and bm: infmap[gm.group(1).upper()] = bm.group(1)
# miro original extracted set (guid -> pe bytes)
miro_pe = {}
for f in os.listdir('/mnt/g/ios26/device/miro_uefi_drivers'):
    if f.endswith('.efi'):
        g = f[:-4].split('__')[-1].upper()
        miro_pe[g] = open('/mnt/g/ios26/device/miro_uefi_drivers/' + f,'rb').read()
print('dodge inf map', len(infmap), 'miro guids', len(miro_pe))

fw = uefi_firmware.AutoParser(fd).parse()
rows = []
def walk(o):
    data = getattr(o, 'data', None)
    if isinstance(data, (bytes, bytearray)) and data[:2] == b'MZ':
        g = guid_str(getattr(o, 'guid', None))
        rows.append((g, bytes(data)))
    for c in getattr(o, 'objects', []) or []: walk(c)
walk(fw)
print('PE32 found', len(rows))
same_miro = 0; named = 0; unk = 0
markers = [b'unixnu.toml', b'Payloads', b'kernel.macho', b'UniXNU', b'unixnu', b'sheng', b'pagani', b'miro']
for g, pe in rows:
    name = infmap.get(g) if g else None
    ismiro = (g in miro_pe) and (miro_pe[g] == pe)
    if ismiro: same_miro += 1
    elif name: named += 1
    else: unk += 1
    tag = []
    for m in markers:
        if m in pe: tag.append(m.decode(errors='replace'))
    fn = f'{name or "unknown"}__{g or "noguid"}.efi'
    open(os.path.join(OUT, fn), 'wb').write(pe)
    print(f'{name or "?":22s} guid={g or "?"} size={len(pe):7d} miro_same={ismiro} markers={",".join(tag)}')
print('summary: identical-to-miro', same_miro, 'named-nonmiro', named, 'unknown', unk)