#!/usr/bin/env python3
import struct
inner=open('/mnt/g/ios26/inner_fv.bin','rb').read()
hdrlen=struct.unpack_from('<H',inner,56)[0]
off=hdrlen; n=0
while off+24<len(inner) and n<10:
    ftype=inner[off+18]
    if ftype==0xFF: break
    size=struct.unpack_from('<I',inner,off+20)[0]&0xFFFFFF
    h=bytearray(inner[off:off+24])
    attr=h[19]; ic=struct.unpack_from('<H',h,16)[0]
    hh=bytearray(h); hh[16]=0; hh[17]=0
    s=sum(hh)&0xFF
    print(f'n={n} type=0x{ftype:x} attr=0x{attr:x} ic=0x{ic:04x} h16=0x{h[16]:02x} h17=0x{h[17]:02x} sum=0x{s:02x} 0x100-sum=0x{(0x100-s)&0xFF:02x} 0xAA-sum=0x{(0xAA-s)&0xFF:02x} sum+0xAA=0x{(s+0xAA)&0xFF:02x}')
    off=(off+size+7)&~7; n+=1