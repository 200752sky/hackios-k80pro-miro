import struct
N='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/mach.development.bcm2837.unstripped.noctf'
d=open(N,'rb').read()
magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII',d,0)
off=32; symtab=None
for i in range(nc):
    cmd,cmdsize=struct.unpack_from('<II',d,off)
    if cmd==0x2: symtab=struct.unpack_from('<IIII',d,off+8)
    off+=cmdsize
print('symtab',symtab)
symoff,nsyms,stroff,strsize=symtab
syms=[]
for i in range(nsyms):
    at=symoff+i*16
    n_strx,ntype,nsect,ndesc,n_value=struct.unpack_from('<IBBHQ',d,at)
    end=d.find(b'\x00',stroff+n_strx)
    s=d[stroff+n_strx:end].decode(errors='replace')
    syms.append((n_value,s))
syms.sort()
import bisect
addrs=[s[0] for s in syms]
for t in (0x7C2C5E4,0x0B03C5E4,0x7C2C5E4+0x580000):
    i=bisect.bisect_right(addrs,t)-1
    print(hex(t),'->',syms[i],'+',hex(t-syms[i][0]))
# find our symbols
for v,s in syms:
    if s in ('_arm_static_if_init','_static_if_init','_miro_kc_slide_ret','_miro_fileset_path','_arm_slide_rebase_and_sign_image','_arm_init'):
        print('SYM',s,hex(v))