import struct
d=open('/mnt/g/ios26/boot26_kernel.macho','rb').read()
def dump(va,ln,name):
    fo=(va & 0xFFFFFFFF) - 0x7004000
    open('/mnt/g/ios26/'+name,'wb').write(d[fo:fo+ln])
    print(name,'va',hex(va),'fo',hex(fo))
dump(0xfffffff00b06dd90,0x80,'cc1.bin')
dump(0xfffffff00b06e8d0,0x90,'cc2.bin')