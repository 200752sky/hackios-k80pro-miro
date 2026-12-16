#!/usr/bin/env python3
"""Extract loadable data and FV/PE32 content from a Qualcomm UEFI ELF (uefi_a)."""
import struct, os, sys

SRC = '/mnt/g/ios26/device/uefi_a.img'
OUT = '/mnt/g/ios26/device/uefi_a_extract'
os.makedirs(OUT, exist_ok=True)
data = open(SRC, 'rb').read()
print('file size', len(data))
assert data[:4] == b'\x7fELF'
is64 = data[4] == 2
e_phoff = struct.unpack_from('<Q', data, 0x20)[0]
e_phentsize = struct.unpack_from('<H', data, 0x36)[0]
e_phnum = struct.unpack_from('<H', data, 0x38)[0]
print('phoff', e_phoff, 'phentsize', e_phentsize, 'phnum', e_phnum)
loads = []
for i in range(e_phnum):
    off = e_phoff + i * e_phentsize
    p_type, p_flags = struct.unpack_from('<II', data, off)
    p_offset, p_vaddr, p_paddr, p_filesz, p_memsz, p_align = struct.unpack_from('<QQQQQQ', data, off + 8)
    if p_type == 1:  # PT_LOAD
        seg = data[p_offset:p_offset + p_filesz]
        loads.append(seg)
        print(f'LOAD #{i} off=0x{p_offset:x} vaddr=0x{p_vaddr:x} filesz=0x{p_filesz:x} memsz=0x{p_memsz:x}')
blob = b''.join(loads)
open(OUT + '/loads.bin', 'wb').write(blob)
print('loads total', len(blob))
# scan for FV signature _FVH
import re
fv = [m.start() for m in re.finditer(b'_FVH', blob)]
print('FVH hits', len(fv), [hex(x) for x in fv[:10]])
# scan for PE32 images
pe = [m.start() for m in re.finditer(b'MZ', blob)]
print('MZ hits', len(pe))
# try uefi_firmware parser on loads
import uefi_firmware
for name, blob2 in (('loads', blob), ('file', data)):
    try:
        p = uefi_firmware.AutoParser(blob2)
        t = p.type()
        print(name, 'autoparser type:', t)
        if t != 'unknown':
            fw = p.parse()
            print(name, 'parsed top:', type(fw).__name__)
    except Exception as e:
        print(name, 'autoparser failed:', e)