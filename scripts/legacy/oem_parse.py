import struct
src=open('/mnt/g/ios26/device/uefi_a.img','rb').read()
e_entry=struct.unpack_from('<Q',src,0x18)[0]
e_phoff=struct.unpack_from('<Q',src,0x20)[0]
e_phentsize=struct.unpack_from('<H',src,0x36)[0]
e_phnum=struct.unpack_from('<H',src,0x38)[0]
segs=[]
for i in range(e_phnum):
    off=e_phoff+i*e_phentsize
    p_type=struct.unpack_from('<I',src,off)[0]
    if p_type!=1: continue
    p_off,p_vaddr,p_paddr,p_filesz,p_memsz,p_align=struct.unpack_from('<QQQQQQ',src,off+8)
    segs.append((p_off,p_vaddr,p_filesz,p_memsz))
print('entry',hex(e_entry),'segs',[(hex(a),hex(b),hex(c),hex(d)) for a,b,c,d in segs])
assert len(segs)==1
p_off,p_vaddr,p_filesz,p_memsz=segs[0]
blob=src[p_off:p_off+p_filesz]
open('/mnt/g/ios26/device/oem_uefi.bin','wb').write(blob)
open('/mnt/g/ios26/device/oem_uefi.info','w').write('%x %x %x %x %x' % (e_entry,p_vaddr,p_filesz,p_memsz,p_off))
print('blob',len(blob),'load vaddr',hex(p_vaddr))