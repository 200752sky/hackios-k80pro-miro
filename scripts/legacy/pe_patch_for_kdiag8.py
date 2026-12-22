import json, struct
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel'
rep=json.load(open(K+'/kernel.json')); lay=rep['statistics']['segment_layout']
slide=int(lay['__TEXT_EXEC']['new'],16)-int(lay['__TEXT_EXEC']['old'],16)
N='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/mach.development.bcm2837.unstripped.noctf'
d=open(N,'rb').read(); magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII',d,0)
off=32; symtab=None
for i in range(nc):
    cmd,cmdsize=struct.unpack_from('<II',d,off)
    if cmd==0x2: symtab=struct.unpack_from('<IIII',d,off+8)
    off+=cmdsize
symoff,nsyms,stroff,strsize=symtab; va=None
for i in range(nsyms):
    at=symoff+i*16; n_strx,ntype,nsect,ndesc,n_value=struct.unpack_from('<IBBHQ',d,at)
    end=d.find(b'\x00',stroff+n_strx); s=d[stroff+n_strx:end].decode(errors='replace')
    if s=='_PE_parse_boot_argn_internal' and n_value: va=n_value; break
final=(va+slide)&0xFFFFFFFFFFFFFFFF
P=K+'/kernel.macho'; kd=bytearray(open(P,'rb').read())
def parse(dd, base):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', dd, base)
    off=base+32; segs=[]; ents=[]
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II', dd, off)
        if cmd==0x19:
            va2,vs,fo,fs=struct.unpack_from('<QQQQ', dd, off+24); segs.append((va2,vs,fo,fs))
        elif cmd==0x80000035:
            ents.append((struct.unpack_from('<Q',dd,off+8)[0], struct.unpack_from('<Q',dd,off+16)[0]))
        off+=cmdsize
    return segs,ents
segs,ents=parse(kd,0); fo=None
for vm,f in ents:
    s2,_=parse(kd,f)
    for sva,vs,o,fs in s2:
        if sva<=final<sva+vs: fo=o+(final-sva); break
    if fo: break
struct.pack_into('<I',kd,fo,0x52800000); struct.pack_into('<I',kd,fo+4,0xD65F03C0)
open('/mnt/g/ios26/kernel_kdiag8.macho','wb').write(bytes(kd))
print('PE patched slide',hex(slide),'final',hex(final),'fo',hex(fo))