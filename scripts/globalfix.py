import struct
src='/mnt/g/ios26/boot26_kernel.macho'
dst='/mnt/g/ios26/kernel_globalfix.macho'
d=bytearray(open(src,'rb').read())
MOV_X16_X30=0xAA1E03F0
XPACI=lambda n: 0xDAC143E0 | n
BLR=lambda n: 0xD63F0000 | (n<<5)
BR=lambda n: 0xD61F0000 | (n<<5)
BR_X16=0xD61F0200
def parse(d, base):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', d, base)
    off=base+32; segs=[]; ents=[]; fix=None
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II', d, off)
        if cmd==0x19:
            va,vs,fo,fs=struct.unpack_from('<QQQQ', d, off+24)
            prot=struct.unpack_from('<I', d, off+60)[0]
            segs.append((va,vs,fo,fs,prot))
        elif cmd==0x80000034:
            fix=struct.unpack_from('<II', d, off+8)
        elif cmd==0x80000035:
            vmaddr,fileoff=struct.unpack_from('<QQ', d, off+8)
            ents.append((vmaddr,fileoff))
        off+=cmdsize
    return segs,ents,fix
segs,ents,fix=parse(d,0)
# 1) clear auth bits on fixup words
fo=fix[0]
starts_offset=struct.unpack_from('<I',d,fo+4)[0]
base=fo+starts_offset
seg_count=struct.unpack_from('<I',d,base)[0]
seg_offsets=list(struct.unpack_from('<%dI'%seg_count,d,base+4))
auth_cleared=0
for so in seg_offsets:
    if so==0: continue
    si=base+so
    size,page_size,pfmt,segoff,max_valid,page_count=struct.unpack_from('<IHHQIH',d,si)
    starts=list(struct.unpack_from('<%dH'%page_count,d,si+22))
    for pg in range(page_count):
        st=starts[pg]
        if st==0xFFFF or (st & 0x8000): continue
        off=st
        while True:
            fa=segoff+pg*page_size+off
            v=struct.unpack_from('<Q',d,fa)[0]
            if v & (1<<63):
                struct.pack_into('<Q',d,fa,v & ~(1<<63)); auth_cleared+=1
            nxt=(v>>51)&0xFFF
            if nxt==0: break
            off+=nxt*4
            if off>=page_size: break
print('auth cleared',auth_cleared)
# 2) find code cave in com.apple.kernel __TEXT_EXEC
ks,ke,kf=parse(d,0)
kern_fo=[e[1] for e in ke if e[0]==0xfffffff007584000 or True][0]
ksegs,kents,kfix=parse(d, [e[1] for e in ke][0])
cave=None
for va,vs,segfo,fs,prot in ksegs:
    if not (prot & 4) or fs==0: continue
    blob=d[segfo:segfo+fs]
    idx=len(blob)
    while idx>0:
        if blob[idx-1]!=0: break
        idx-=1
    if len(blob)-idx >= 0x800:
        cave_fo=segfo+((idx+15)&~15)
        cave_va=va+((idx+15)&~15)
        cave=(cave_va,cave_fo)
        print('cave in seg',hex(va),'va',hex(cave_va),'fo',hex(cave_fo))
        break
if cave is None: raise SystemExit('no cave')
cave_va,cave_fo=cave
# build trampolines
blr_base=cave_va
br_base=cave_va+31*16
blob=bytearray()
for n in range(31):
    blob+=struct.pack('<IIII',MOV_X16_X30,XPACI(n),BLR(n),BR_X16)
for n in range(31):
    blob+=struct.pack('<II',XPACI(n),BR(n))
d[cave_fo:cave_fo+len(blob)]=blob
print('trampolines bytes',len(blob))
# 3) replace PAC branches with bl/b to trampolines
def classify(w):
    if (w & 0xFFFFFC1F) in (0xD61F081F,0xD61F0C1F):
        return ('br',(w>>5)&31)
    if (w & 0xFFFFFC1F) in (0xD63F081F,0xD63F0C1F):
        return ('blr',(w>>5)&31)
    if (w & 0xFFE0FC00) in (0xD71F0800,0xD71F0C00):
        return ('br',(w>>5)&31)
    if (w & 0xFFE0FC00) in (0xD73F0800,0xD73F0C00):
        return ('blr',(w>>5)&31)
    return None
total=0
for vm,fo2 in ents:
    s2,_,_=parse(d,fo2)
    for va,vs,segfo,fs,prot in s2:
        if not (prot & 4) or fs==0: continue
        n=0
        for off in range(segfo, segfo+fs-3, 4):
            w=struct.unpack_from('<I',d,off)[0]
            c=classify(w)
            if not c: continue
            kind,rn=c
            pc=va+(off-segfo)
            if kind=='blr':
                tgt=blr_base+rn*16
                imm=((tgt-pc)>>2)&0x3FFFFFF
                word=0x94000000|imm
            else:
                tgt=br_base+rn*8
                imm=((tgt-pc)>>2)&0x3FFFFFF
                word=0x14000000|imm
            struct.pack_into('<I',d,off,word); n+=1
        total+=n
print('branch sites retargeted',total)
open(dst,'wb').write(bytes(d))
print('wrote',dst)