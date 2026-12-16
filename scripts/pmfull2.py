import struct, bisect
N='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/mach.development.bcm2837.unstripped.noctf'
d=open(N,'rb').read()
magic,_,_,ft,nc,_,_=struct.unpack_from('<IIIIIII',d,0)
off=32; segs=[]; symtab=None
for i in range(nc):
    cmd,cmdsize=struct.unpack_from('<II',d,off)
    if cmd==0x2: symtab=struct.unpack_from('<IIII',d,off+8)
    elif cmd==0x19:
        va,vs,fo,fs=struct.unpack_from('<QQQQ',d,off+24); segs.append((va,vs,fo,fs))
    off+=cmdsize
symoff,nsyms,stroff,strsize=symtab
target=None
for i in range(nsyms):
    at=symoff+i*16
    n_strx,ntype,nsect,ndesc,n_value=struct.unpack_from('<IBBHQ',d,at)
    if n_strx>=strsize: continue
    end=d.find(b'\x00',stroff+n_strx)
    nm=d[stroff+n_strx:end].decode(errors='replace')
    if nm=='__ZN11OSMetaClass11postModLoadEPv': target=n_value; break
print('postModLoad', hex(target))
def vatoff(va):
    for v,vs,fo,fs in segs:
        if v<=va<v+vs: return fo+(va-v)
    return None
fo=vatoff(target)
open('/mnt/g/ios26/pmfull.bin','wb').write(d[fo:fo+0x470])
print('extracted', hex(fo), 'addr', hex(target))