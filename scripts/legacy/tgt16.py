import struct, json
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel/kernel.macho'
d=open(K,'rb').read()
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
segs,ents=parse(d,0)
caller=0xfffffff009f84d90
for e,fo2 in ents:
    s2,_=parse(d,fo2)
    for name,sva,vs,o,fs in s2:
        if sva<=caller<sva+vs: print('caller kext',e,name,hex(sva))
# reference target
REF='/home/g12233/UniXNU-main/out/ipsw/23F84/kernelcache.decompressed'
ref=open(REF,'rb').read()
def parser(dd, base):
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
rsegs,rents=parser(ref,0)
raw=0xfffffe000ae3efd0
fo=None;owner=None;segname=None
for e,fo2 in rents:
    s2,_=parser(ref,fo2)
    for name,sva,vs,o,fs in s2:
        if sva<=raw<sva+vs: owner=e;segname=name;fo=o+(raw-sva);break
    if fo: break
print('target owner',owner,segname,'fo',hex(fo))
open('/mnt/g/ios26/tgt16.bin','wb').write(ref[fo:fo+0x80])
print('adjust',hex(raw))