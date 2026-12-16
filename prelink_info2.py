import struct
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel/kernel.macho'
d=open(K,'rb').read()
magic,_,_,ft,nc,_,_=struct.unpack_from('<IIIIIII',d,0)
print('magic',hex(magic),'filetype',ft,'ncmds',nc)
off=32
for i in range(nc):
    cmd,cmdsize=struct.unpack_from('<II',d,off)
    if cmd==0x19:
        segname=d[off+8:off+24].split(b'\x00')[0].decode(errors='replace'); nsects=struct.unpack_from('<I',d,off+64)[0]
        so=off+72
        for s in range(nsects):
            sect=d[so:so+16].split(b'\x00')[0].decode(errors='replace')
            addr,size,offset=struct.unpack_from('<QQI',d,so+32)
            if 'PRELINK' in sect or 'PRELINK' in segname: print(segname,sect,hex(addr),hex(size),hex(offset))
            so+=80
    off+=cmdsize
i=d.find(b'bplist00')
print('bplist at', hex(i) if i>=0 else None)