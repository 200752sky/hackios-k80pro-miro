import struct
d=open('/mnt/g/ios26/boot26_kernel.macho','rb').read()
def parse(d, base):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', d, base)
    off=base+32; segs=[]; ents=[]
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II', d, off)
        if cmd==0x19:
            name=d[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
            va,vs,fo,fs=struct.unpack_from('<QQQQ', d, off+24)
            prot=struct.unpack_from('<I',d,off+60)[0]
            segs.append((name,va,vs,fo,fs,prot))
        elif cmd==0x80000035:
            vmaddr,fileoff=struct.unpack_from('<QQ', d, off+8)
            ents.append((vmaddr,fileoff))
        off+=cmdsize
    return segs,ents
segs,ents=parse(d,0)
allsegs=list(segs)
for vm,f in ents:
    s2,_=parse(d,f)
    allsegs+=s2
lo=0xfffffff00a72dd00; hi=0xfffffff00a72dd10
hits=[]
for nm,va,vs,fo,fs,prot in allsegs:
    if not (prot&4) or fs==0: continue
    for o in range(fo, fo+fs-3, 4):
        w=struct.unpack_from('<I',d,o)[0]
        pc=va+(o-fo)
        tgt=None
        op=w&0xFC000000
        if op in (0x94000000,0x14000000):
            imm=w&0x3FFFFFF
            if imm&(1<<25): imm-=(1<<26)
            tgt=(pc+(imm<<2))&0xFFFFFFFFFFFFFFFF
        elif (w&0x7E000000)==0x34000000:  # cbz/cbnz
            imm=((w>>5)&0x7FFFF)<<2
            if imm&(1<<20): imm-=(1<<21)
            tgt=(pc+imm)&0xFFFFFFFFFFFFFFFF
        elif (w&0x7E000000)==0x36000000:  # tbz/tbnz
            imm=(((w>>19)&0x1FFF)<<2)|((w>>5)&0x3FFF)
            if imm&(1<<15): imm-=(1<<16)
            tgt=(pc+imm)&0xFFFFFFFFFFFFFFFF
        if tgt is not None and lo<=tgt<hi:
            hits.append((pc,tgt,w))
print('branches into panic block:',len(hits))
for pc,tgt,w in hits[:20]: print(hex(pc),'->',hex(tgt),hex(w))