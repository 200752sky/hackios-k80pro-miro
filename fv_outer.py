#!/usr/bin/env python3
import struct
fd=open('/mnt/g/ios26/boot26_fd.bin','rb').read()
hdrlen=struct.unpack_from('<H', fd, 48)[0]
fvlen=struct.unpack_from('<Q', fd, 32)[0]
print('hdrlen',hex(hdrlen),'fvlen',hex(fvlen))
off=hdrlen
for i in range(4):
    guid=fd[off:off+16]; ic=struct.unpack_from('<H', fd, off+16)[0]; ftype=fd[off+18]; attr=fd[off+19]
    size=struct.unpack_from('<I', fd, off+20)[0] & 0xFFFFFF; state=fd[off+23]
    print(f'file{i} off=0x{off:x} type=0x{ftype:x} attr=0x{attr:x} size=0x{size:x} ic=0x{ic:04x} state=0x{state:x} guid={guid.hex()}')
    if ftype in (0xFF,) or size==0: break
    # sections
    p=off+24; end=off+size; j=0
    while p+4<=end and j<8:
        ssize=struct.unpack_from('<I', fd, p)[0] & 0xFFFFFF; stype=fd[p+3]
        print(f'   sec{j} off=0x{p:x} type=0x{stype:x} size=0x{ssize:x}')
        if stype in (0x02,0x01,0x18):
            g=fd[p+4:p+20]; doff=struct.unpack_from('<H', fd, p+20)[0]; attrs=struct.unpack_from('<H', fd, p+22)[0]
            print(f'     guidsec guid={g.hex()} dataoff=0x{doff:x} attrs=0x{attrs:x}')
        p += (ssize+3)&~3; j+=1
    off += (size+7)&~7