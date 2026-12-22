import json, struct, bisect
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel'
N='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/mach.development.bcm2837.unstripped.noctf'
m=json.load(open(K+'/kernel.map.json'))
funcs={int(k,16):v for k,v in m['functions'].items()}
slide=int(json.load(open(K+'/kernel.json'))['collection_slide'],0)
nat=open(N,'rb').read()
def parse(dd, base):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', dd, base)
    off=base+32; symtab=None
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II', dd, off)
        if cmd==0x2: symtab=struct.unpack_from('<IIII',dd,off+8)
        off+=cmdsize
    return symtab
symtab=parse(nat,0)
symoff,nsyms,stroff,strsize=symtab
sym=[]
for i in range(nsyms):
    at=symoff+i*16
    n_strx,ntype,nsect,ndesc,n_value=struct.unpack_from('<IBBHQ',nat,at)
    end=nat.find(b'\x00',stroff+n_strx)
    s=nat[stroff+n_strx:end].decode(errors='replace')
    if n_value and s.startswith('_'): sym.append((n_value,s))
sym.sort(); addrs=[a for a,_ in sym]
oldmap=sorted(funcs.items())
olds=[o for o,_ in oldmap]
missing=[0xfffffe000a76c000,0xfffffe000a7b50f8,0xfffffe000a7f3364,0xfffffe000a938124,0xfffffe000a96a0c4,0xfffffe000acf9870,0xfffffe000ae96de0,0xfffffe000b007294]
for t in missing:
    i=bisect.bisect_left(olds,t)-1
    prev=None
    if i>=0:
        o,v=oldmap[i]
        nv=int(v['native'],16)
        j=bisect.bisect_right(addrs,nv)-1
        nm=sym[j][1] if j>=0 else '?'
        # count how many syms between nv and next old?
        # candidate = next symbol after nv
        cand=sym[j+1][1] if j+1<len(sym) else '?'
        prev=(hex(o),hex(nv),nm,v.get('how'),'next_candidate',cand)
    print(hex(t),'=>',prev)