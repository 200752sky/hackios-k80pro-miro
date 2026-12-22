import json, struct, bisect
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel'
m=json.load(open(K+'/kernel.map.json'))
funcs={int(k,16):v for k,v in m['functions'].items()}
raw=0xfffffe000ae3efd0
olds=sorted(funcs)
i=bisect.bisect_left(olds,raw)-1
print('prev:',[(hex(olds[j]),funcs[olds[j]]['name'],funcs[olds[j]]['native'],funcs[olds[j]]['how']) for j in range(max(0,i-2),i+1)])
j=bisect.bisect_right(olds,raw)
print('next:',[(hex(olds[j+k]),funcs[olds[j+k]]['name'],funcs[olds[j+k]]['native'],funcs[olds[j+k]]['how']) for k in range(0,min(3,len(olds)-j))])
# native symbol order: find prev native addr and next entries
N='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/mach.development.bcm2837.unstripped.noctf'
d=open(N,'rb').read()
magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII',d,0)
off=32;symtab=None
for i2 in range(nc):
    cmd,cmdsize=struct.unpack_from('<II',d,off)
    if cmd==0x2: symtab=struct.unpack_from('<IIII',d,off+8)
    off+=cmdsize
symoff,nsyms,stroff,strsize=symtab
sym=[]
for i2 in range(nsyms):
    at=symoff+i2*16
    n_strx,ntype,nsect,ndesc,n_value=struct.unpack_from('<IBBHQ',d,at)
    if n_value:
        end=d.find(b'\x00',stroff+n_strx)
        sym.append((n_value,d[stroff+n_strx:end].decode(errors='replace')))
sym.sort()
for name in ('prev','next'):
    pass
print('--- around native address of prev pair:')
prev=funcs[olds[i]]
nv=int(prev['native'],16)
k=bisect.bisect_right([a for a,_ in sym],nv)-1
for j2 in range(k-2,k+4):
    if 0<=j2<len(sym): print(hex(sym[j2][0]),sym[j2][1])