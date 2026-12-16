#!/usr/bin/env python3
import struct, re
inner = open('/mnt/g/ios26/inner_fv.bin','rb').read()
print('inner len', len(inner), hex(len(inner)))
print('head 96', inner[:96].hex())
print('FVH positions', [m.start() for m in re.finditer(b'_FVH', inner[:4096])])
print('as ascii', inner[:96])
# try parse each candidate FVH
for sig in [m.start() for m in re.finditer(b'_FVH', inner[:4096])]:
    fvlen = struct.unpack_from('<Q', inner, sig-8)[0]
    hdrlen = struct.unpack_from('<H', inner, sig+8)[0]
    attrs = struct.unpack_from('<I', inner, sig+4)[0]
    print(f'sig {hex(sig)} fvlen 0x{fvlen:x} hdrlen 0x{hdrlen:x} attrs 0x{attrs:x}')
    off = hdrlen; cnt=0
    while off+24 <= len(inner) and cnt < 5:
        size = struct.unpack_from('<I', inner, off+20)[0] & 0xFFFFFF
        ftype = inner[off+18]
        print(f'  file@{hex(off)} type=0x{ftype:x} size=0x{size:x}')
        off += (size+7)&~7; cnt += 1
        if ftype==0xFF or size==0: break