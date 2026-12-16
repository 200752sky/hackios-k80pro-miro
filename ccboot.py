import struct
N='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/mach.development.bcm2837.unstripped.noctf'
d=open(N,'rb').read()
magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII',d,0)
off=32; symtab=None; segs=[]
for i in range(nc):
    cmd,cmdsize=struct.unpack_from('<II',d,off)
    if cmd==0x2: symtab=struct.unpack_from('<IIII',d,off+8)
    elif cmd==0x19:
        va,vs,fo,fs=struct.unpack_from('<QQQQ',d,off+24); segs.append((va,vs,fo,fs))
    off+=cmdsize
symoff,nsyms,stroff,strsize=symtab
va=None
for i in range(nsyms):
    at=symoff+i*16
    n_strx,ntype,nsect,ndesc,n_value=struct.unpack_from('<IBBHQ',d,at)
    end=d.find(b'\x00',stroff+n_strx)
    s=d[stroff+n_strx:end].decode(errors='replace')
    if s=='_source_corecrypto14_bootstrap' and n_value: va=n_value; break
print('sym',hex(va))
fo=None
for sva,vs,o,fs in segs:
    if sva<=va<sva+vs: fo=o+(va-sva); break
open('/mnt/g/ios26/ccboot.bin','wb').write(d[fo:fo+0x140])
print('adjust',hex(va))