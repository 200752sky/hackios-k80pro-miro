#!/usr/bin/env python3
import struct, gzip, io, zlib, os
F = '/mnt/c/Users/G12233/Desktop/boot26.img'
data = open(F,'rb').read()
print('size', len(data))
magic = data[:8]; print('magic', magic)
ksize, kaddr, rsize, raddr, ssize, saddr, tags, page = struct.unpack_from('<8I', data, 8)
print(f'kernel_size={ksize} kernel_addr=0x{kaddr:x} ramdisk_size={rsize} page_size={page}')
if page <= 0: page = 2048
start = page
seg = data[start:start+ksize]
print('segment head', seg[:16].hex(), 'len', len(seg))
rest = data[start+ksize:]
print('tail len', len(rest), 'tail head', rest[:32].hex() if rest else None)
# scan whole file for gzip streams, dtb, XNUP, PE, XNU strings
import re
for name, pat in [('gzip', b'\x1f\x8b\x08'), ('dtb', b'\xd0\x0d\xfe\xed'), ('XNUP', b'XNUP'), ('PE', b'MZ'), ('' )]:
    pass
for name, pat in [('gzip', b'\x1f\x8b\x08'), ('dtb', b'\xd0\x0d\xfe\xed'), ('XNUP', b'XNUP'), ('xnu', b'xnu-'), ('Darwin', b'Darwin'), ('loader.efi', b'loader.efi')]:
    hits = [m.start() for m in re.finditer(re.escape(pat), data)]
    print(name, 'hits', len(hits), [hex(h) for h in hits[:6]])