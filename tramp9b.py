import struct
src='/mnt/g/ios26/kernel_tramp7.macho'
dst='/mnt/g/ios26/kernel_tramp9b.macho'
d=bytearray(open(src,'rb').read())
def parse(d, base):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', d, base)
    off=base+32; segs=[]; ents=[]
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II', d, off)
        if cmd==0x19:
            name=d[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
            va,vs,fo,fs=struct.unpack_from('<QQQQ', d, off+24)
            prot=struct.unpack_from('<I', d, off+60)[0]
            segs.append((name,va,vs,fo,fs,prot))
        elif cmd==0x80000035:
            vmaddr,fileoff=struct.unpack_from('<QQ', d, off+8)
            ents.append((vmaddr,fileoff))
        off+=cmdsize
    return segs,ents
segs,ents=parse(d,0)
kern_entry=[e for e in ents if e[0]==0xfffffff007584000][0]
ksegs,_=parse(d,kern_entry[1])
print('entry segments:')
stub_range=None
for name,va,vs,fo,fs,prot in ksegs:
    print(' ',name,hex(va),hex(vs),'fo',hex(fo),'prot',hex(prot))
    if va<=0xfffffff00a709f00<va+vs and vs<0x1000000:
        stub_range=(va,va+vs)
print('stub_range', [hex(x) for x in stub_range] if stub_range else None)
if not stub_range: raise SystemExit('no stub range')
lo,hi=stub_range
def va_to_fo(va):
    for name,sva,vs,segfo,fs,prot in ksegs:
        if sva<=va<sva+vs: return segfo+(va-sva)
    return None
targets=set()
for vm,f in ents:
    s2,_=parse(d,f)
    for name,va,vs,segfo,fs,prot in s2:
        if not (prot&4) or fs==0: continue
        for off in range(segfo, segfo+fs-3, 4):
            w=struct.unpack_from('<I',d,off)[0]
            if (w & 0xFC000000)!=0x94000000: continue
            imm=w & 0x3FFFFFF
            if imm & (1<<25): imm-=(1<<26)
            pc=va+(off-segfo)
            tgt=(pc+(imm<<2)) & 0xFFFFFFFFFFFFFFFF
            if lo<=tgt<hi: targets.add(tgt)
print('stub entries called',len(targets))
n=0
for t in sorted(targets):
    fo=va_to_fo(t)
    if fo is None: continue
    struct.pack_into('<I',d,fo,0x52800000)
    struct.pack_into('<I',d,fo+4,0xD65F03C0)
    n+=1
print('patched',n)
open(dst,'wb').write(bytes(d))
print('wrote',dst)