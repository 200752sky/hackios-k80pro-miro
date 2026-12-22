import struct
d=bytearray(open('/mnt/g/ios26/boot26_kernel.macho','rb').read())
cave_va=0xfffffff00a9b2a30
cave_fo=0x39aea30
fmt=b'slot using x8 = %016llx\n\x00'
fmt_va=cave_va+0x40
panic=0xfffffff00b093dd0
def adrp(rd,target,pc):
    imm=((target>>12)-(pc>>12))
    return 0x90000000|((imm&3)<<29)|(((imm>>2)&0x7FFFF)<<5)|rd
def addi(rd,rn,imm): return 0x91000000|((imm&0xFFF)<<10)|(rn<<5)|rd
def bw(t,p): return 0x14000000|(((t-p)>>2)&0x3FFFFFF)
code=bytearray(); pc=cave_va
def e(w): code.extend(struct.pack('<I',w))
e(0xAA0803E1)  # mov x1,x8
e(adrp(0,fmt_va,pc+4)); e(addi(0,0,fmt_va & 0xFFF))
e(bw(panic,pc+12))
print('stub len',len(code))
d[cave_fo:cave_fo+len(code)]=bytes(code)
d[cave_fo+0x40:cave_fo+0x40+len(fmt)]=fmt
# patch blraaz x8 at 0xa7e0144 -> b cave
tgt=0xfffffff00a7e0144
fo=(tgt & 0xFFFFFFFF)-0x7004000
old=struct.unpack_from('<I',d,fo)[0]
print('site old',hex(old),'fo',hex(fo))
imm=((cave_va-tgt)>>2)&0x3FFFFFF
struct.pack_into('<I',d,fo,0x14000000|imm)
open('/mnt/g/ios26/kernel_slotdiag.macho','wb').write(bytes(d))
print('wrote kernel_slotdiag')