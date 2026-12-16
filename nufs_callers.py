import struct, bisect
N='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/mach.development.bcm2837.unstripped.noctf'
d=open(N,'rb').read()
magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII',d,0)
off=32; symtab=None; segs=[]
for i in range(nc):
    cmd,cmdsize=struct.unpack_from('<II',d,off)
    if cmd==0x2: symtab=struct.unpack_from('<IIII',d,off+8)
    elif cmd==0x19:
        va,vs,fo,fs=struct.unpack_from('<QQQQ',d,off+24)
        segs.append((va,vs,fo,fs))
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
    return syms[i][1], t-syms[i][0]
target=[v for v,s in syms if s=='_native_ufs_progress_text'][0]
print('native_ufs_progress_text',hex(target))
calls=[]
for va,vs,fo,fs in segs:
    if not (vs and fs): continue
    for o in range(fo, fo+fs-3, 4):
        w=struct.unpack_from('<I',d,o)[0]
        if (w & 0xFC000000)!=0x94000000: continue
        imm=w&0x3FFFFFF
        if imm & (1<<25): imm-=(1<<26)
        pc=va+(o-fo)
        if ((pc+(imm<<2))&0xFFFFFFFFFFFFFFFF)==target: calls.append(pc)
print('callers',len(calls),[hex(c) for c in calls][:10])
for c in calls[:10]:
    nm,delta=resolve(c)
    print('caller',hex(c),nm,'+',hex(delta))