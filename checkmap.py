import struct
d=open('/mnt/g/ios26/check_kernel.macho','rb').read()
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
kern_entry=[e for e in ents if e[0]==0xfffffff007584000][0]
ksegs,_=parse(d,kern_entry[1])
for name,va,vs,fo,fs,prot in ksegs:
    print(name,hex(va),hex(vs),'fo',hex(fo))
def va2fo(va):
    for name,sva,vs,segfo,fs,prot in ksegs:
        if sva<=va<sva+vs: return segfo+(va-sva)
    return None
for va in (0xfffffff00b0436d0,0xfffffff00b06ddbc,0xfffffff00b08f850):
    fo=va2fo(va)
    print(hex(va),'fo',hex(fo) if fo else None,'bytes',d[fo:fo+8].hex() if fo else '')