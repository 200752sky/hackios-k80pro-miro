import struct
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel/kernel.macho'
d=open(K,'rb').read()
magic,_,_,ft,nc,_,_=struct.unpack_from('<IIIIIII',d,0)
off=32; segs=[]
for i in range(nc):
    cmd,cmdsize=struct.unpack_from('<II',d,off)
    if cmd==0x19:
        segname=d[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
        va,vs,fo,fs=struct.unpack_from('<QQQQ',d,off+24); segs.append((segname,va,vs,fo,fs))
    off+=cmdsize
def vatoff(va):
    for n,v,s,fo,fs in segs:
        if v<=va<v+s: return fo+(va-v)
    return None
km=0xfffffff00b5d8b80
fo=vatoff(km)
print('kmod fileoff', hex(fo) if fo else None)
next_p,iv,ident=struct.unpack_from('<QII',d,fo)
name=d[fo+16:fo+80].split(b'\x00')[0].decode(errors='replace')
ver=d[fo+80:fo+144].split(b'\x00')[0].decode(errors='replace')
refc,=struct.unpack_from('<i',d,fo+144)
addr,size,hdr,start,stop=struct.unpack_from('<QQQQQ',d,fo+152)
print('name',name,'ver',ver,'refc',refc)
print('address',hex(addr),'size',hex(size),'hdr',hex(hdr))
print('start',hex(start),'stop',hex(stop))
sf=vatoff(start) if start else None
print('start fileoff', hex(sf) if sf else None)