import struct
d=open('/mnt/g/ios26/boot26_kernel.macho','rb').read()
msg=b'HALTED: no software reboot'
idx=d.find(msg)
print('msg off',hex(idx) if idx>=0 else -1)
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
msg_va=None
for nm,va,vs,fo,fs,prot in allsegs:
    if fo<=idx<fo+fs: msg_va=va+(idx-fo); break
print('msg_va',hex(msg_va) if msg_va else None)
page=msg_va & ~0xFFF; off12=msg_va & 0xFFF
hits=[]
for nm,va,vs,fo,fs,prot in allsegs:
    if not (prot&4) or fs==0: continue
    for o in range(fo, fo+fs-7, 4):
        w1=struct.unpack_from('<I',d,o)[0]; w2=struct.unpack_from('<I',d,o+4)[0]
        if (w1 & 0x9F000000)!=0x90000000: continue
        if (w2 & 0xFFC00000)!=0x91000000: continue
        pc=va+(o-fo)
        rd=w1&31; rd2=w2&31
        if rd!=rd2: continue
        immhi=(w1>>5)&0x7FFFF; immlo=(w1>>29)&3
        imm=((immhi<<2)|immlo); 
        if imm & (1<<20): imm-=(1<<21)
        tgt=(pc & ~0xFFF)+ (imm<<12)
        addimm=(w2>>10)&0xFFF
        if tgt+addimm==msg_va: hits.append(pc)
print('refs',len(hits),[hex(h) for h in hits[:10]])