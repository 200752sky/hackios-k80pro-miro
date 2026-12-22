import struct
REF='/home/g12233/UniXNU-main/out/ipsw/23F84/kernelcache.decompressed'
ref=open(REF,'rb').read()
def parse(dd, base):
    magic,_,_,ft,nc,_,_=struct.unpack_from('<IIIIIII',dd,base)
    off=base+32; segs=[]; ents=[]
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II',dd,off)
        if cmd==0x19:
            name=dd[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
            va,vs,fo,fs=struct.unpack_from('<QQQQ',dd,off+24); segs.append((name,va,vs,fo,fs))
        elif cmd==0x80000035:
            eid_off=struct.unpack_from('<I',dd,off+24)[0]
            eid=dd[off+eid_off:].split(b'\x00')[0].decode(errors='replace')
            ents.append((eid,struct.unpack_from('<Q',dd,off+16)[0]))
        off+=cmdsize
    return segs,ents
_,rents=parse(ref,0)
pc_old=0xfffffe0008d488e0
for e,fo2 in rents:
    s2,_=parse(ref,fo2)
    for name,sva,vs,fo,fs in s2:
        if sva<=pc_old<sva+vs:
            print('owner',e,name,'seg va',hex(sva),'off',hex(pc_old-sva))
            raise SystemExit
print('not found in entries')