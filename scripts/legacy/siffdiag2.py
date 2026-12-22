import struct
d=bytearray(open('/mnt/g/ios26/kernel_siffdiag.macho','rb').read())
cave_va=0xfffffff00a9b2a30
# patch _static_if_init entry 0xa7e00b4
tgt=0xfffffff00a7e00b4
fo=tgt-0x7004000
old=struct.unpack_from('<I',d,fo)[0]
imm=((cave_va-tgt)>>2)&0x3FFFFFF
struct.pack_into('<I',d,fo,0x14000000|imm)
print('static_if_init entry old',hex(old),'patched fo',hex(fo))
open('/mnt/g/ios26/kernel_siffdiag2.macho','wb').write(bytes(d))
print('wrote kernel_siffdiag2')