import struct
d=bytearray(open('/mnt/g/ios26/kernel_tramp17.macho','rb').read())
cave_va=0xfffffff00a9b2a30
cave_fo=0x39aea30
tramp_off=0x1a0
tramp_va=cave_va+tramp_off
tramp_fo=cave_fo+tramp_off
null_va=tramp_va+16
null_fo=tramp_fo+16
# trampoline: mov x16,x9 ; xpaci x16 ; cbz x16, null ; br x16
code=bytearray()
def e(w): code.extend(struct.pack('<I',w))
e(0xAA0903F0)
e(0xDAC143F0)
# cbz x16, null (offset from this instr to null_va)
cbz_pc=tramp_va+8
imm=((null_va-cbz_pc)>>2)&0x7FFFF
e(0xB4000000 | (imm<<5) | 16)
e(0xD61F0200)
# null stub: mov w0,#0 ; ret
nullcode=struct.pack('<II',0x52800000,0xD65F03C0)
d[tramp_fo:tramp_fo+len(code)]=bytes(code)
d[null_fo:null_fo+len(nullcode)]=nullcode
# patch site 0xa707bb0 bl -> tramp
site_va=0xfffffff00a707bb0
site_fo=0x3703bb0
old=struct.unpack_from('<I',d,site_fo)[0]
print('site old',hex(old))
imm=((tramp_va-site_va)>>2)&0x3FFFFFF
struct.pack_into('<I',d,site_fo,0x94000000|imm)
open('/mnt/g/ios26/kernel_tramp18.macho','wb').write(bytes(d))
print('wrote tramp18, tramp',hex(tramp_va),'null',hex(null_va))