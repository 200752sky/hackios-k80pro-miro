import struct, bisect
N='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/mach.development.bcm2837.unstripped.noctf'
d=open(N,'rb').read()
magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII',d,0)
off=32; symtab=None
for i in range(nc):
    cmd,cmdsize=struct.unpack_from('<II',d,off)
    if cmd==0x2: symtab=struct.unpack_from('<IIII',d,off+8)
    off+=cmdsize
symoff,nsyms,stroff,strsize=symtab
syms=[]
for i in range(nsyms):
    at=symoff+i*16
    n_strx,ntype,nsect,ndesc,n_value=struct.unpack_from('<IBBHQ',d,at)
    end=d.find(b'\x00',stroff+n_strx)
    s=d[stroff+n_strx:end].decode(errors='replace')
    if n_value: syms.append((n_value,s))
syms.sort(); addrs=[s[0] for s in syms]
slide=0x3410000
for t in (0xfffffff00b03c5e4,):
    nt=(t-slide)&0xFFFFFFFFFFFFFFFF
    i=bisect.bisect_right(addrs,nt)-1
    print(hex(t),'native',hex(nt),'->',syms[i][1],'+',hex(nt-syms[i][0]))