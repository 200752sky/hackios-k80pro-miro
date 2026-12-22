#!/usr/bin/env python3
import zlib, struct, re, os
F = '/mnt/c/Users/G12233/Desktop/boot26.img'
data = open(F,'rb').read()
OUT = '/mnt/g/ios26/stub/boot26_blob.bin'
os.makedirs('/mnt/g/ios26/stub', exist_ok=True)
# stream-decompress gzip at 0x1000
d = zlib.decompressobj(16 + zlib.MAX_WBITS)
chunks = []
src = data[0x1000:]
i = 0
while True:
    piece = src[i:i+1<<20]
    if not piece: break
    chunks.append(d.decompress(piece))
    i += len(piece)
    if d.eof: break
blob = b''.join(chunks)
print('blob size', len(blob))
open(OUT,'wb').write(blob)
# FVH hits
fh = [m.start() for m in re.finditer(b'_FVH', blob)]
print('FVH hits', [hex(x) for x in fh[:5]])
# XNUP
x = blob.find(b'XNUP')
print('XNUP at', hex(x))
# parse container
if x >= 0:
    magic, csize = struct.unpack_from('<4sI', blob, x)
    print('container magic', magic, 'size', csize)
    off = x + 8
    end = off + csize
    entries = []
    while off < end:
        name = blob[off:off+16].split(b'\x00')[0]
        size, rsv = struct.unpack_from('<II', blob, off+16)
        off += 24
        if not name:
            print('container end at', hex(off))
            break
        payload = blob[off:off+size]
        entries.append((name, size, payload))
        off += (size + 15) & ~15
    for name, size, payload in entries:
        print(f'  entry {name.decode(errors="replace"):14s} size={size}')
        open(f'/mnt/g/ios26/stub/entry_{name.decode(errors="replace")}.bin','wb').write(payload)
# boot shim/FD: check bytes at start
print('blob head', blob[:16].hex())