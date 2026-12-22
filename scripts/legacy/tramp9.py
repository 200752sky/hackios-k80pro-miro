import struct
src='/mnt/g/ios26/kernel_tramp7.macho'
dst='/mnt/g/ios26/kernel_tramp9.macho'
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
stub_va=None; stub_vs=None
for name,va,vs,fo,fs,prot in segs:
    if va<=0xfffffff00a709f00<va+vs:
        stub_va,stub_vs=va,vs; print('stub seg(top)',name,hex(va),hex(vs)); break
if stub_va is None:
    for vm,f in ents:
        s2,_=parse(d,f)
        for name,va,vs,fo,fs,prot in s2:
            if va<=0xfffffff00a709f00<va+vs:
                stub_va,stub_vs=va,vs; print('stub seg(entry)',name,hex(va),hex(vs)); break
        if stub_va: break
# collect bl targets into stub segment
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
            if stub_va<=tgt<stub_va+stub_vs: targets.add(tgt)
print('stub entries called',len(targets))
# map target VA to file offset using entry segments again
def va_to_fo(va):
    for vm,f in ents:
        s2,_=parse(d,f)
        for name,sva,vs,segfo,fs,prot in s2:
            if sva<=va<sva+vs: return segfo+(va-sva)
    return None
n=0
for t in sorted(targets):
    fo=va_to_fo(t)
    if fo is None: continue
    struct.pack_into('<I',d,fo,0x52800000)
    struct.pack_into('<I',d,fo+4,0xD65F03C0)
    n+=1
print('stub entries patched',n)
open(dst,'wb').write(bytes(d))
print('wrote',dst)