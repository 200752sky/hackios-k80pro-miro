#!/usr/bin/env python3
import struct, re
blob = open('/mnt/g/ios26/stub/boot26_blob.bin','rb').read()
def dump(off, n=64):
    b = blob[off:off+n]
    print(f'0x{off:x}: {b.hex()}  {b[:32]}')
for off in (0x0, 0xb0, 0x3000b0, 0x3000d0, 0x9a9a80, 0x9a9afa, 0x9a9b20):
    dump(off)
print('--- search ascii names')
for pat in [b'kernel\x00', b'loader.efi', b'ramdisk', b'rdfile', b'apfs', b'boot-id', b'BUILD', b'XNUP']:
    hits = [m.start() for m in re.finditer(re.escape(pat), blob)]
    print(pat, len(hits), [hex(h) for h in hits[:5]])