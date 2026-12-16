#!/usr/bin/env python3
import struct, os
img = open('/mnt/g/ios26/boot26_esp.img','rb').read()
bps, spc, rsvd, nfats = struct.unpack_from('<HBHB', img, 11)
fatsz = struct.unpack_from('<I', img, 36)[0]
rootclus = struct.unpack_from('<I', img, 44)[0]
fat_off = rsvd*bps
fat = img[fat_off:fat_off+fatsz*bps]
data_off = fat_off + nfats*fatsz*bps
CL = spc*bps
def clus_off(c): return data_off + (c-2)*CL
def fat_next(c): return struct.unpack_from('<I', fat, c*4)[0] & 0x0FFFFFFF
def chain(c, limit=200000):
    out = []; n = 0
    while 2 <= c < 0x0FFFFFF8 and n < limit:
        out.append(c); c = fat_next(c); n += 1
    return out
def read_clusters(cs): return b''.join(img[clus_off(c):clus_off(c)+CL] for c in cs)
entries = []
def walk(clus, path):
    data = read_clusters(chain(clus))[: CL]
    lfn = []
    i = 0
    while i + 32 <= len(data):
        e = data[i:i+32]; i += 32
        if e[0] == 0: break
        if e[0] == 0xE5: lfn = []; continue
        attr = e[11]
        if attr == 0x0F:
            lfn.insert(0, e[1:11] + e[14:26] + e[28:32]); continue
        if attr & 0x08: lfn = []; continue
        name = None
        if lfn:
            try: name = b''.join(lfn).decode('utf-16-le','replace').split('\x00')[0]
            except Exception: name = None
        lfn = []
        short = e[:8].decode('latin1').rstrip(); ext = e[8:11].decode('latin1').rstrip()
        if not name: name = short + ('.'+ext if ext else '')
        lclus = struct.unpack_from('<H', e, 26)[0] | (struct.unpack_from('<H', e, 20)[0] << 16)
        size = struct.unpack_from('<I', e, 28)[0]
        if attr & 0x10:
            if name in ('.','..'): continue
            entries.append((path+'/'+name,'DIR',0,lclus))
            if path.count('/') < 4: walk(lclus, path+'/'+name)
        else:
            entries.append((path+'/'+name,'FILE',size,lclus))
walk(rootclus, '')
for p,t,s,c in entries: print(f'{t:4s} {s:10d} clus={c:6d} {p}')
print('total', len(entries))
# extract files < 3MB except .efi? extract all small ones
OUT='/mnt/g/ios26/boot26_esp'
os.makedirs(OUT, exist_ok=True)
for p,t,s,c in entries:
    if t=='FILE' and s < 4*1024*1024:
        data = read_clusters(chain(c))[:s]
        dst = OUT + p
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        open(dst,'wb').write(data)
print('extracted small files')