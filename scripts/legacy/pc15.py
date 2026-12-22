import json, struct, bisect
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel'
rep=json.load(open(K+'/kernel.json'))
slide=int(rep['statistics']['segment_layout']['__TEXT_EXEC']['new'],16)-int(rep['statistics']['segment_layout']['__TEXT_EXEC']['old'],16)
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
syms=[]
for i in range(nsyms):
    at=symoff+i*16
    n_strx,ntype,nsect,ndesc,n_value=struct.unpack_from('<IBBHQ',d,at)
    end=d.find(b'\x00',stroff+n_strx)
    s=d[stroff+n_strx:end].decode(errors='replace')
    if n_value: syms.append((n_value,s))
syms.sort(); addrs=[a for a,_ in syms]
for pc in (0xfffffff00af0f870,):
    nt=(pc-slide)&0xFFFFFFFFFFFFFFFF
    i=bisect.bisect_right(addrs,nt)-1
    print('slide',hex(slide),'pc',hex(pc),'native',hex(nt),'sym',syms[i][1],'+',hex(nt-syms[i][0]))
    fo=None
    for va,vs,o,fs in segs:
        if va<=nt<va+vs: fo=o+(nt-va); break
    start=nt-0x80
    open('/mnt/g/ios26/pc15.bin','wb').write(d[fo-0x80:fo+0x50])
    print('adjust',hex(start))