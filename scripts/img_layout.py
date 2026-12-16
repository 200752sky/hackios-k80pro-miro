#!/usr/bin/env python3
import zlib, struct, re
F='/mnt/g/ios26/boot26.img'
data=open(F,'rb').read()
# gzip stream at 4096: decompress fully, get compressed length
d=zlib.decompressobj(16+zlib.MAX_WBITS)
out=d.decompress(data[4096:])
print('gzip out', len(out), 'unused', len(d.unused_data))
gz_len = len(data)-4096-len(d.unused_data)
print('gzip stream length', gz_len)
# dtb offset found earlier
dtb_off = 4096 + gz_len
print('dtb offset', dtb_off, 'bytes', data[dtb_off:dtb_off+8].hex())
tot = struct.unpack('>I', data[dtb_off+4:dtb_off+8])[0]
print('dtb total', tot)
tail_start = dtb_off + tot
tail = data[tail_start:]
print('tail start', tail_start, 'tail len', len(tail))
print('tail head hex', tail[:64].hex())
print('tail strings', [s for s in re.findall(rb'[ -~]{4,}', tail)][:10])
print('file size', len(data), 'expected kernel_size', struct.unpack_from('<I', data, 8)[0])