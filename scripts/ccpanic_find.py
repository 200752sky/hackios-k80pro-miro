import struct
d=bytearray(open('/mnt/g/ios26/boot26_kernel.macho','rb').read())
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
def va2fo(va):
    for nm,sva,vs,segfo,fs,prot in allsegs:
        if sva<=va<sva+vs: return segfo+(va-sva)
    return None
def rw(va):
    fo=va2fo(va)
    return struct.unpack_from('<I',d,fo)[0], fo
target=0x52802C88
hits=[]
for nm,va,vs,fo,fs,prot in allsegs:
    if not (prot&4) or fs==0: continue
    for o in range(fo, fo+fs-3, 4):
        if struct.unpack_from('<I',d,o)[0]==target: hits.append(va+(o-fo))
def dec_adrp(w,pc):
    rd=w&31
    imm=((w>>5)&0x7FFFF)<<2 | ((w>>29)&3)
    if imm & (1<<20): imm-=(1<<21)
    return rd,(pc & ~0xFFF)+(imm<<12)
matches=[]
for h in hits:
    x9va=None
    for k in range(0,0x30,4):
        w=struct.unpack_from('<I',d,va2fo(h+k))[0]
        if (w & 0x9F000000)==0x90000000:
            rd,t=dec_adrp(w,h+k)
            if rd==9:
                w2=struct.unpack_from('<I',d,va2fo(h+k+4))[0]
                if (w2 & 0xFFC00000)==0x91000000:
                    t2=t+((w2>>10)&0xFFF)
                    fo=va2fo(t2)
                    if fo:
                        s=d[fo:fo+20].split(b'\x00')[0]
                        if b'corecrypto' in s: matches.append((h,t2,s))
    # end
print('matches',[(hex(a),hex(b),c) for a,b,c in matches])