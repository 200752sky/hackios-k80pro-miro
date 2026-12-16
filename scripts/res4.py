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
def resolve(t):
    i=bisect.bisect_right(addrs,t)-1
    return syms[i][1],t-syms[i][0],syms[i][0]
slide=0xa75c000-0x72e0000
t=0xfffffff00b03c5e4
nt=(t-slide)&0xFFFFFFFFFFFFFFFF
print('slide',hex(slide),'native',hex(nt))
nm,delta,base=resolve(nt)
print('symbol',nm,'+',hex(delta),'funcbase',hex(base))
for s in ('_arm_static_if_init','_arm_init','_miro_kc_slide_ret','_miro_fileset_path','_arm_slide_rebase_and_sign_image'):
    hits=[hex(v) for v,ss in syms if ss==s]
    print(s,hits[:3])