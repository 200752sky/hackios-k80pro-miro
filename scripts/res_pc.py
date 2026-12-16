import struct, bisect
N='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/mach.development.bcm2837.unstripped.noctf'
d=open(N,'rb').read()
magic,_,_,ft,nc,_,_=struct.unpack_from('<IIIIIII',d,0)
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
    if n_strx>=strsize or not n_value: continue
    end=d.find(b'\x00',stroff+n_strx)
    syms.append((n_value,d[stroff+n_strx:end].decode(errors='replace')))
syms.sort(); addrs=[a for a,_ in syms]
slide=0x3480000
for name,af in (('pc',0xfffffff00aeae11c),('lr',0xfffffff00aeae0d0),('caller',0xfffffff00b0ee020)):
    a=(af-slide)&0xFFFFFFFFFFFFFFFF
    i=bisect.bisect_right(addrs,a)-1
    print(name,hex(af),'->',syms[i][1]+'+'+hex(a-syms[i][0]) if i>=0 else '?')