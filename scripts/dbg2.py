#!/usr/bin/env python3
import struct, lzma, uefi_firmware
G='/mnt/g/ios26'
orig=open(G+'/inner_fv.bin','rb').read()
print('orig inner len',len(orig))
for name,b in (('orig',orig),):
    try:
        p=uefi_firmware.AutoParser(b); print(name,'type',p.type())
    except Exception as e: print(name,'err',e)
# original payload lzma header
payload=open(G+'/inner_fv.lzma','rb').read()
print('orig lzma head 13', payload[:13].hex())
new_fd=open(G+'/boot26_fixed_fd.bin','rb').read()
body=new_fd[0xe000+24:]
sec_size=struct.unpack_from('<I',body,0)[0]&0xFFFFFF
new_payload=body[0x18:sec_size]
print('new lzma head 13', new_payload[:13].hex())
new_inner=lzma.decompress(new_payload)
print('new inner len',len(new_inner),'head',new_inner[:32].hex())
# compare orig vs new FV header (first 96 bytes)
print('orig head', orig[:96].hex())
# detect FV in new inner and check header bytes
sig=new_inner.find(b'_FVH',32,64); base=sig-40
print('new base',base,'header',new_inner[base:base+96].hex())
# parse new inner with AutoParser
try:
    p=uefi_firmware.AutoParser(new_inner); print('new inner type',p.type())
except Exception as e: print('new err',e)