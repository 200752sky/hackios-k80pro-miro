#!/usr/bin/env python3
import zlib, gzip, io, re
F = '/mnt/c/Users/G12233/Desktop/boot26.img'
data = open(F,'rb').read()

def try_gunzip(off, maxout=64*1024*1024):
    d = zlib.decompressobj(16 + zlib.MAX_WBITS)
    out = d.decompress(data[off:], maxout)
    return out

for off in (0x1000, 0x406719):
    print('=== gzip at', hex(off))
    try:
        out = try_gunzip(off)
        print('  decompressed', len(out), 'head', out[:16].hex())
        open(f'/mnt/g/ios26/stub/boot26_gz_{off:x}.bin','wb').write(out)
        for name, pat in [('XNU',b'XNU'),('xnuloader',b'xnuloader'),('UEFI',b'UEFI'),('SILICIUM',b'SILICIUM'),('BootShim',b'BootShim'),('XNUP',b'XNUP'),('Darwin',b'Darwin'),('kernel',b'kernel'),('panel',b'panel'),('miro',b'miro')]:
            hits = [m.start() for m in re.finditer(re.escape(pat), out)]
            if hits: print('   ', name, len(hits), [hex(h) for h in hits[:4]])
    except Exception as e:
        print('  gunzip failed:', e)
# dtb parse at 0x1ad9edc
import struct
dtoff = 0x1ad9edc
# simple fdt scan backwards for magic at dtoff
print('=== dtb head', data[dtoff:dtoff+8].hex())
# parse fdt totalsize
tot = struct.unpack('>I', data[dtoff+4:dtoff+8])[0]
print('dtb total size', tot, 'file tail', len(data)-dtoff)
# extract model strings
print('dtb strings sample:', data[dtoff:dtoff+200])