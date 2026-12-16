#!/usr/bin/env python3
import struct, lzma, os
IMG='/mnt/g/ios26/boot26.img'
data=open(IMG,'rb').read()
fd_off=0x1000  # blob offset inside kernel gzip: shim(176)+fd; blob itself starts at... verify
# We had blob extracted already
blob=open('/mnt/g/ios26/stub/boot26_blob.bin','rb').read()
fd=blob[0xb0:0xb0+0x300000]
print('fd len', len(fd))
# file1 at 0xe000
file1_off=0xe000
sec_off=file1_off+24
sec_size=struct.unpack_from('<I', fd, sec_off)[0] & 0xFFFFFF
stype=fd[sec_off+3]
print('sec off', hex(sec_off), 'size', hex(sec_size), 'type', hex(stype))
guid=fd[sec_off+4:sec_off+20]
print('guid bytes', guid.hex())
dataoff=struct.unpack_from('<H', fd, sec_off+20)[0]
attrs=struct.unpack_from('<H', fd, sec_off+22)[0]
print('dataoff', hex(dataoff), 'attrs', hex(attrs))
payload_off=sec_off+dataoff
payload_len=sec_size-dataoff
print('payload', hex(payload_off), 'len', hex(payload_len))
payload=fd[payload_off:payload_off+payload_len]
open('/mnt/g/ios26/inner_fv.lzma','wb').write(payload)
print('lzma head', payload[:16].hex())
try:
    inner=lzma.decompress(payload)
    print('inner FV size', len(inner), hex(len(inner)))
    open('/mnt/g/ios26/inner_fv.bin','wb').write(inner)
    print('inner head', inner[:8].hex(), 'FVH at', inner.find(b'_FVH'))
except Exception as e:
    print('lzma fail', e)