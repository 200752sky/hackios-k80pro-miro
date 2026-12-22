#!/usr/bin/env python3
import struct, re, os
blob = open('/mnt/g/ios26/stub/boot26_blob.bin','rb').read()
print('blob', len(blob))
# FV header at 0xd8 _FVH at +40? find 'FVH' signature and parse FvLength at sigoff-8+32
for sig in [m.start() for m in re.finditer(b'_FVH', blob)]:
    base = sig - 0x28  # 'FVH' at offset 40 of FV header (sig 4 '_FVH' => _FVH at 40; '_' at 40?)
    for cand in (sig-0x28, sig-0x2c, sig-0x24):
        if cand < 0: continue
        try:
            length = struct.unpack_from('<Q', blob, cand+32)[0]
            hdrlen = struct.unpack_from('<H', blob, cand+48)[0]
            if 0 < length < len(blob) and 0x30 <= hdrlen <= 0x200:
                print(f'FV at 0x{cand:x} len=0x{length:x} hdrlen=0x{hdrlen:x}')
        except Exception: pass
# scan XNUP candidates
hits = [m.start() for m in re.finditer(b'XNUP', blob)]
print('XNUP hits', len(hits), [hex(h) for h in hits[:10]])
for h in hits:
    if h + 8 > len(blob): continue
    size = struct.unpack_from('<I', blob, h+4)[0]
    if 0 < size <= len(blob) - h - 8:
        print(f'candidate container at 0x{h:x} size=0x{size:x} end=0x{h+8+size:x}')