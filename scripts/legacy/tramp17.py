import struct
d=bytearray(open('/mnt/g/ios26/kernel_tramp16.macho','rb').read())
loop_va=0xfffffff00b08e2d4
loop_fo=(loop_va & 0xFFFFFFFF)-0x7004000
stub_va=0xfffffff00a9b2bb0
old=struct.unpack_from('<I',d,loop_fo)[0]
print('halt2 wfe old',hex(old),'fo',hex(loop_fo))
imm=((stub_va-loop_va)>>2)&0x3FFFFFF
struct.pack_into('<I',d,loop_fo,0x14000000|imm)
open('/mnt/g/ios26/kernel_tramp17.macho','wb').write(bytes(d))
print('patched halt2, wrote tramp17')