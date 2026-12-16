import struct
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel/kernel.macho'
d=open(K,'rb').read()
magic,_,_,ft,nc,_,_=struct.unpack_from('<IIIIIII',d,0)
off=32; segs=[]; ents=[]
for i in range(nc):
    cmd,cmdsize=struct.unpack_from('<II',d,off)
    if cmd==0x19:
        name=d[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
        va,vs,fo,fs=struct.unpack_from('<QQQQ',d,off+24); segs.append((name,va,vs,fo,fs))
    elif cmd==0x80000035:
        eid_off=struct.unpack_from('<I',d,off+24)[0]
        eid=d[off+eid_off:].split(b'\x00')[0].decode(errors='replace')
        ents.append((eid,struct.unpack_from('<Q',d,off+16)[0]))
    off+=cmdsize
def parse(dd, base):
    magic,_,_,ft,cn,_,_=struct.unpack_from('<IIIIIII',dd,base)
    o=base+32; ss=[]
    for i in range(cn):
        cmd,cmdsize=struct.unpack_from('<II',dd,o)
        if cmd==0x19:
            name=dd[o+8:o+24].split(b'\x00')[0].decode(errors='replace')
            va,vs,fo,fs=struct.unpack_from('<QQQQ',dd,o+24); ss.append((name,va,vs,fo,fs))
        o+=cmdsize
    return ss
def owner(addr):
    for e,fo2 in ents:
        try: ss=parse(d,fo2)
        except Exception: continue
        for n,v,vs,o,fs in ss:
            if v<=addr<v+vs: return e
    return '?'
for target in (0xfffffff009f85110,0xfffffff009f802d8):
    print(hex(target),'owner',owner(target))
def vatoff(va):
    for n,v,vs,o,fs in segs:
        if v<=va<v+vs: return o+(va-v)
    return None
for name,pc,size in (('ctor',0xfffffff009f85110,256),('callee',0xfffffff009f802b0,320)):
    fo=vatoff(pc)
    open('/mnt/g/ios26/%s.bin'%name,'wb').write(d[fo:fo+size])
    print(name,'fileoff',hex(fo))