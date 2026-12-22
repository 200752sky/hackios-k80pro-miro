import struct
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel/kernel.macho'
d=open(K,'rb').read()
magic,_,_,ft,nc,_,_=struct.unpack_from('<IIIIIII',d,0)
off=32; segs=[]
for i in range(nc):
    cmd,cmdsize=struct.unpack_from('<II',d,off)
    if cmd==0x19:
        name=d[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
        va,vs,fo,fs=struct.unpack_from('<QQQQ',d,off+24); segs.append((name,va,vs,fo,fs))
    off+=cmdsize
def vatoff(va):
    for n,v,vs,o,fs in segs:
        if v<=va<v+vs: return o+(va-v)
    return None
for name,pc,size in (('tail',0xfffffff009f84d40,384),):
    fo=vatoff(pc); open('/mnt/g/ios26/%s.bin'%name,'wb').write(d[fo:fo+size]); print(name,hex(fo))