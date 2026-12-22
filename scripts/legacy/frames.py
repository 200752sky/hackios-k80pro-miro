import struct, bisect
N='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/mach.development.bcm2837.unstripped.noctf'
d=open(N,'rb').read()
magic,_,_,ft,nc,_,_=struct.unpack_from('<IIIIIII',d,0)
off=32;segs=[]
for i in range(nc):
    cmd,cmdsize=struct.unpack_from('<II',d,off)
    if cmd==0x19:
        va,vs,fo,fs=struct.unpack_from('<QQQQ',d,off+24); segs.append((va,vs,fo,fs))
    off+=cmdsize
syms=[]
off=32;symtab=None
for i in range(nc):
    cmd,cmdsize=struct.unpack_from('<II',d,off)
    if cmd==0x2: symtab=struct.unpack_from('<IIII',d,off+8)
    off+=cmdsize
symoff,nsyms,stroff,strsize=symtab
for i in range(nsyms):
    at=symoff+i*16
    n_strx,ntype,nsect,ndesc,n_value=struct.unpack_from('<IBBHQ',d,at)
    if n_strx>=strsize or not n_value: continue
    end=d.find(b'\x00',stroff+n_strx)
    syms.append((n_value,d[stroff+n_strx:end].decode(errors='replace')))
syms.sort(); addrs=[a for a,_ in syms]
slide=0x3480000
for name,pc in (('F05',0xfffffff00a9d47e4),('F04',0xfffffff00a9d61d0)):
    nt=(pc-slide)&0xFFFFFFFFFFFFFFFF
    i=bisect.bisect_right(addrs,nt)-1
    print(name, hex(nt), syms[i][1], '+', hex(nt-syms[i][0]))