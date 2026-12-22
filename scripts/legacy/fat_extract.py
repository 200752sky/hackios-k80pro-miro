#!/usr/bin/env python3
import struct, os
blob = open('/mnt/g/ios26/stub/boot26_blob.bin','rb').read()
base = 0x3000b0
bs = blob[base:base+512]
bps, spc, rsvd, nfats, rootent, tot16, media, fatsz16 = struct.unpack_from('<HBHBHHBH', bs, 11)
fatsz = struct.unpack_from('<I', bs, 36)[0]
rootclus = struct.unpack_from('<I', bs, 44)[0]
fat_off = base + rsvd*bps
fat_bytes = fatsz*bps
fat = blob[fat_off:fat_off+fat_bytes]
data_off = fat_off + nfats*fat_bytes
OUT = '/mnt/g/ios26/boot26_esp'
os.makedirs(OUT, exist_ok=True)
def clus_off(c): return data_off + (c-2)*spc*bps
def clus_data(c, n): return blob[clus_off(c):clus_off(c)+n]
def fat_next(c): return struct.unpack_from('<I', fat, c*4)[0] & 0x0FFFFFFF
def read_chain(c, size=None):
    out = b''
    while 2 <= c < 0x0FFFFFF8:
        out += clus_data(c, spc*bps)
        c = fat_next(c)
        if size is not None and len(out) >= size: break
    return out[:size] if size is not None else out
entries_all = []
def walk(clus, path):
    d = clus_data(clus, spc*bps)
    lfn = []
    i = 0
    while i + 32 <= len(d):
        e = d[i:i+32]; i += 32
        if e[0] == 0: break
        if e[0] == 0xE5: lfn = []; continue
        attr = e[11]
        if attr == 0x0F:
            name = e[1:11] + e[14:26] + e[28:32]
            lfn.insert(0, name)
            continue
        if attr & 0x08: lfn = []; continue
        short = e[:8].decode('latin1').rstrip()
        ext = e[8:11].decode('latin1').rstrip()
        name = short + ('.' + ext if ext else '')
        if lfn:
            try:
                name = b''.join(lfn).decode('utf-16-le', errors='replace').split('\x00')[0]
            except Exception: pass
        lfn = []
        lclus = struct.unpack_from('<H', e, 26)[0] | (struct.unpack_from('<H', e, 20)[0] << 16)
        size = struct.unpack_from('<I', e, 28)[0]
        if attr & 0x10:
            if name not in ('.', '..'):
                entries_all.append((path + '/' + name, 'DIR', 0))
                walk(lclus, path + '/' + name)
        else:
            entries_all.append((path + '/' + name, 'FILE', size))
            try:
                data = read_chain(lclus, size)
                dst = OUT + path + '/' + name
                os.makedirs(os.path.dirname(dst), exist_ok=True)
                open(dst, 'wb').write(data)
            except Exception as ex:
                print('extract fail', name, ex)
walk(rootclus, '')
for p, t, s in entries_all:
    print(f'{t:4s} {s:10d} {p}')
print('total', len(entries_all))