#!/usr/bin/env python3
import struct, re
F = '/mnt/c/Users/G12233/Desktop/boot26.img'
data = open(F,'rb').read()
print('size', len(data))
for off in range(8, 64, 4):
    v = struct.unpack_from('<I', data, off)[0]
    print(f'  @{off:3d} 0x{v:08x} {v}')
print('name ascii:', data[48:64])
print('cmdline:', data[64:64+128].split(b'\x00')[0])
print('cmdline longer:', data[64:576].split(b'\x00')[0][:200])
for page in (1024, 2048, 4096):
    seg = data[page:page+32]
    print(f'page {page}: head {seg.hex()}')
# scan markers
for name, pat in [('gzip', b'\x1f\x8b\x08'), ('dtb', b'\xd0\x0d\xfe\xed'), ('XNUP', b'XNUP'), ('Darwin', b'Darwin'), ('xnu-', b'xnu-'), ('loader.efi', b'loader.efi'), ('cdrom', b'simple-b')]:
    hits = [m.start() for m in re.finditer(re.escape(pat), data)]
    print(name, 'hits', len(hits), [hex(h) for h in hits[:6]])
# dump strings near markers
d = [m.start() for m in re.finditer(b'Darwin', data)]
for h in d[:3]:
    print('Darwin ctx:', data[max(0,h-40):h+60])
m = data.find(b'xiaomi,miro')
print('xiaomi,miro at', hex(m) if m>=0 else None)
if m>=0: print('ctx:', data[m-60:m+80])