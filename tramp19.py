import struct
d=bytearray(open('/mnt/g/ios26/kernel_tramp18.macho','rb').read())
loop_va=0xfffffff00b08e2d4
loop_fo=(loop_va & 0xFFFFFFFF)-0x7004000
struct.pack_into('<I',d,loop_fo,0xD503205F)  # restore wfe (persistent halt)
open('/mnt/g/ios26/kernel_tramp19diag.macho','wb').write(bytes(d))
print('wrote tramp19diag')