import struct
REF='/home/g12233/UniXNU-main/out/ipsw/23F84/kernelcache.decompressed'
ref=open(REF,'rb').read()
def parse(dd, base):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', dd, base)
    off=base+32; segs=[]; ents=[]
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II', dd, off)
        if cmd==0x19:
            name=dd[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
            va,vs,fo,fs=struct.unpack_from('<QQQQ', dd, off+24); segs.append((name,va,vs,fo,fs))
        elif cmd==0x80000035:
            eid_off=struct.unpack_from('<I',dd,off+24)[0]
            eid=dd[off+eid_off:].split(b'\x00')[0].decode(errors='replace')
            ents.append((eid,struct.unpack_from('<Q',dd,off+16)[0]))
        off+=cmdsize
    return segs,ents
segs,ents=parse(ref,0)
def owners(va):
    out=[]
    for e,fo2 in ents:
        s2,_=parse(ref,fo2)
        for name,sva,vs,fo,fs in s2:
            if sva<=va<sva+vs: out.append((e,name,hex(sva),hex(vs)))
    return out
for va in (0xfffffe000a702e14,0xfffffe000a709400,0xfffffe000a6f94c4,0xfffffe000a6d0700):
    print(hex(va), owners(va)[:3])