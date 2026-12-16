import struct
d=open('/mnt/g/ios26/kernel_tramp7.macho','rb').read()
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
trap=0xfffffff00b093ff0
bl_sites=[]; b_sites=[]
for vm,f in ents:
    s2,_=parse(d,f)
    for name,va,vs,fo,fs,prot in s2:
        if not (prot&4) or fs==0: continue
        for off in range(fo, fo+fs-3, 4):
            w=struct.unpack_from('<I',d,off)[0]
            op=w & 0xFC000000
            if op not in (0x94000000,0x14000000): continue
            imm=w & 0x3FFFFFF
            if imm & (1<<25): imm-=(1<<26)
            pc=va+(off-fo)
            tgt=(pc+(imm<<2)) & 0xFFFFFFFFFFFFFFFF
            if tgt!=trap: continue
            if op==0x94000000: bl_sites.append((pc,off))
            else: b_sites.append((pc,off))
print('bl sites',len(bl_sites),'b sites',len(b_sites))
print('b samples',[hex(p) for p,_ in b_sites[:10]])
print('bl samples',[hex(p) for p,_ in bl_sites[:10]])
# disassemble stub at 0xa702e14
va=0xfffffff00a702e14
fo=None
for vm,ff in ents:
    s2,_=parse(d,ff)
    for name,sva,vs,segfo,fs,prot in s2:
        if sva<=va<sva+vs: fo=segfo+(va-sva); break
    if fo: break
print('stub 0xa702e14 fileoff',hex(fo) if fo else None)
if fo: open('/mnt/g/ios26/stub3.bin','wb').write(d[fo:fo+64]); print(d[fo:fo+64].hex())