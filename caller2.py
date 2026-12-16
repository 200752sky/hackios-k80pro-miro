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
def seg_of(eid):
    for e,fo2 in ents:
        if e==eid: return parse(ref,fo2)[0]
cseg=seg_of('com.apple.kec.corecrypto')
def va2fo(va):
    for name,sva,vs,fo,fs in cseg:
        if sva<=va<sva+vs: return fo+(va-sva)
    return None
pc=0xfffffe000a6f94c4
fo=va2fo(pc-4)
w,=struct.unpack_from('<I',ref,fo)
imm=w&0x3FFFFFF
if imm & (1<<25): imm-=(1<<26)
tgt=(pc-4+(imm<<2))&0xFFFFFFFFFFFFFFFF
print('ref caller',hex(pc),'BL word',hex(w),'target',hex(tgt))
print('raw addr from panic x0?',hex(0xfffffff2dbd40820))