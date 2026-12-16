#!/usr/bin/env python3
import struct, lzma
G='/mnt/g/ios26'
orig_fd=open(G+'/stub/boot26_blob.bin','rb').read()[0xb0:0xb0+0x300000]
new_fd=open(G+'/boot26_fixed_fd.bin','rb').read()

def show_ffs(fd, off, label):
    h=fd[off:off+24]
    size=struct.unpack_from('<I',h,20)[0]&0xFFFFFF
    body=fd[off+24:off+size]
    ic=struct.unpack_from('<H',h,16)[0]
    hh=bytearray(h); hh[16]=0; hh[17]=0
    s_hdr=sum(hh)&0xFF
    s_body=sum(body)&0xFF
    print(f'{label}: off=0x{off:x} size=0x{size:x} ic=0x{ic:04x} type=0x{h[18]:x} attr=0x{h[19]:x} state=0x{h[23]:x}')
    print(f'   hdr_sum=0x{s_hdr:02x} -> 0xAA-sum=0x{(0xAA-s_hdr)&0xFF:02x}, 0x100-sum=0x{(0x100-s_hdr)&0xFF:02x}, sum+0xAA=0x{(s_hdr+0xAA)&0xFF:02x}')
    print(f'   body_sum=0x{s_body:02x} -> 0xAA-sum=0x{(0xAA-s_body)&0xFF:02x}, 0x100-sum=0x{(0x100-s_body)&0xFF:02x}')
    print(f'   expected header_csum={h[16]:02x} expected file_csum={h[17]:02x}')

show_ffs(orig_fd,0xe000,'orig file1')
show_ffs(new_fd,0xe000,'new  file1')

print('=== new inner FV parse test')
f1h=new_fd[0xe000:0xe000+24]
size=struct.unpack_from('<I',f1h,20)[0]&0xFFFFFF
body=new_fd[0xe000+24:0xe000+size]
sec_size=struct.unpack_from('<I',body,0)[0]&0xFFFFFF; stype=(struct.unpack_from('<I',body,0)[0]>>24)&0xFF
print('new sec size',hex(sec_size),'type',hex(stype))
payload=body[0x18:sec_size]
inner=lzma.decompress(payload)
print('inner len',len(inner))
import uefi_firmware
try:
    fw=uefi_firmware.AutoParser(inner).parse()
    print('inner parse type', type(fw).__name__, 'objects', len(getattr(fw,'objects',[]) or []))
    cnt=[0]
    def walk(o):
        d=getattr(o,'data',None)
        if isinstance(d,(bytes,bytearray)) and d[:2]==b'MZ': cnt[0]+=1
        for c in getattr(o,'objects',[]) or []: walk(c)
    walk(fw); print('inner PE32', cnt[0])
except Exception as e:
    print('inner parse failed', e)

print('=== FV header checksum check')
sig=inner.find(b'_FVH',32,64); base=sig-40
hdrlen=struct.unpack_from('<H',inner,base+48)[0]
print(f'base={base} hdrlen=0x{hdrlen:x} fvlen=0x{struct.unpack_from("<Q",inner,base+32)[0]:x}')
print('header bytes', inner[base:base+hdrlen].hex())
s=0
for i in range(base,base+hdrlen,2): s=(s+struct.unpack_from('<H',inner,i)[0])&0xFFFF
print('16-bit sum of header', hex(s))