import struct
d=bytearray(open('/mnt/g/ios26/kernel_tramp11.macho','rb').read())
cave_fo=0x39aea30
cave_va=0xfffffff00a9b2a30
stub_off=0x180
stub_va=cave_va+stub_off
stub_fo=cave_fo+stub_off
stub=bytes.fromhex('200180520080b072030000d400000014')
d[stub_fo:stub_fo+len(stub)]=stub
loop_fo=0x408b850
loop_va=0xfffffff00b08f850
imm=((stub_va-loop_va)>>2)&0x3FFFFFF
struct.pack_into('<I',d,loop_fo,0x14000000|imm)
print('stub at',hex(stub_va),'loop patched at',hex(loop_va))
open('/mnt/g/ios26/kernel_tramp12.macho','wb').write(bytes(d))
print('wrote tramp12')