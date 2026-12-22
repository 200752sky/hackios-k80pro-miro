import struct
d=open('/mnt/g/ios26/kernel_kdiag.macho','rb').read()
def parse(d, base):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', d, base)
    off=base+32; segs=[]; ents=[]
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II', d, off)
        if cmd==0x19:
            name=d[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
            va,vs,fo,fs=struct.unpack_from('<QQQQ', d, off+24)
            segs.append((name,va,vs,fo,fs))
        elif cmd==0x80000035:
            ents.append((struct.unpack_from('<Q',d,off+8)[0], struct.unpack_from('<Q',d,off+16)[0]))
        off+=cmdsize
    return segs,ents
segs,ents=parse(d,0)
allsegs=list(segs)
for vm,f in ents:
    s2,_=parse(d,f)
    allsegs+=s2
msg=b'miro-fixup-diag: fileset=%d slide_ret=%d slot0=%016llx slot1=%016llx'
idx=d.find(msg)
print('msg fileoff',hex(idx) if idx>=0 else -1)
msg_va=None
for nm,va,vs,fo,fs in allsegs:
    if fo<=idx<fo+fs: msg_va=va+(idx-fo); print('seg',nm); break
print('msg_va',hex(msg_va) if msg_va else None)
if msg_va:
    page=msg_va & ~0xFFF; off12=msg_va & 0xFFF
    refs=[]
    for nm,va,vs,fo,fs in allsegs:
        if not vs or 'TEXT' not in nm: continue
        for o in range(fo, fo+fs-8, 4):
            w1=struct.unpack_from('<I',d,o)[0]
            if (w1 & 0x9F000000)!=0x90000000: continue
            imm=((w1>>5)&0x7FFFF)<<2 | ((w1>>29)&3)
            if imm & (1<<20): imm-=(1<<21)
            pc=va+(o-fo)
            tgt=(pc & ~0xFFF)+(imm<<12)
            w2=struct.unpack_from('<I',d,o+4)[0]
            if (w2 & 0xFFC00000)!=0x91000000: continue
            if (w2&31)!=(w1&31): continue
            if tgt+((w2>>10)&0xFFF)==msg_va: refs.append(pc)
    print('refs',[hex(x) for x in refs])