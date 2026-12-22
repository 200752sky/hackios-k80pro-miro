import struct
src='/mnt/g/ios26/boot26_kernel.macho'
dst='/mnt/g/ios26/kernel_final.macho'
d=bytearray(open(src,'rb').read())
NOP=0xD503201F
PAC2={0xDAC10000,0xDAC10400,0xDAC10800,0xDAC10C00,0xDAC11000,0xDAC11400,0xDAC11800,0xDAC11C00}
PACZ={0xDAC12000,0xDAC12400,0xDAC12800,0xDAC12C00,0xDAC13000,0xDAC13400,0xDAC13800,0xDAC13C00}
ZBR={0xD61F081F:0xD61F0000,0xD61F0C1F:0xD61F0000,0xD63F081F:0xD63F0000,0xD63F0C1F:0xD63F0000}
NBR={0xD7000800:0xD61F0000,0xD7000C00:0xD61F0000,0xD7200800:0xD63F0000,0xD7200C00:0xD63F0000}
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
# clear auth fixups
fo=fix[0]
so=struct.unpack_from('<I',d,fo+4)[0]
base=fo+so
seg_count=struct.unpack_from('<I',d,base)[0]
seg_offsets=list(struct.unpack_from('<%dI'%seg_count,d,base+4))
auth=0
for s in seg_offsets:
    if s==0: continue
    si=base+s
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
                struct.pack_into('<Q',d,fa,v & ~(1<<63)); auth+=1
            nxt=(v>>51)&0xFFF
            if nxt==0: break
            off+=nxt*4
            if off>=page_size: break
print('fixup auth cleared',auth)
# patch executable instructions
tot_pac=0; tot_br=0
for vm,f in ents:
    s2,_,_=parse(d,f)
    for va,vs,segfo,fs,prot in s2:
        if not (prot & 4) or fs==0: continue
        for off in range(segfo, segfo+fs-3, 4):
            w=struct.unpack_from('<I',d,off)[0]
            if (w & 0xFFE0FC00) in PAC2 or (w & 0xFFFFFC00) in PACZ:
                struct.pack_into('<I',d,off,NOP); tot_pac+=1; continue
            if (w & 0xFFFFFC1F) in ZBR:
                rn=(w>>5)&31
                struct.pack_into('<I',d,off,ZBR[w & 0xFFFFFC1F] | (rn<<5)); tot_br+=1; continue
            if (w & 0xFFE0FC1F) in NBR:
                rn=(w>>5)&31
                struct.pack_into('<I',d,off,NBR[w & 0xFFE0FC1F] | (rn<<5)); tot_br+=1; continue
print('pac ops noped',tot_pac,'branches plain',tot_br)
open(dst,'wb').write(bytes(d))
print('wrote',dst)