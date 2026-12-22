import struct
FIN='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel/kernel.macho'
REF='/home/g12233/UniXNU-main/out/ipsw/23F84/kernelcache.decompressed'
def parse(dd, base):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', dd, base)
    if magic!=0xfeedfacf: return None
    off=base+32; segs=[]; ents=[]
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II', dd, off)
        if cmd==0x19:
            name=dd[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
            va,vs,fo,fs=struct.unpack_from('<QQQQ', dd, off+24); segs.append((name,va,vs,fo,fs))
        elif cmd==0x80000035:
            vm,fo2=struct.unpack_from('<QQ',dd,off+8)
            eid_off=struct.unpack_from('<I',dd,off+24)[0]
            eid=dd[off+eid_off:].split(b'\x00')[0].decode(errors='replace')
            ents.append((eid,vm,fo2))
        off+=cmdsize
    return segs,ents
fin=open(FIN,'rb').read(); ref=open(REF,'rb').read()
fsegs,fents=parse(fin,0); rsegs,rents=parse(ref,0)
def entry_segs(dd,ents,eid):
    for e,vm,fo2 in ents:
        if e==eid:
            return parse(dd,fo2)[0]
    return None
def find_owner(dd,segs,ents,va):
    for e,vm,fo2 in ents:
        s2=parse(dd,fo2)[0]
        for name,sva,vs,fo,fs in s2:
            if sva<=va<sva+vs: return e,(name,sva,vs,fo,fs)
    return None,None
eid,seg=find_owner(fin,fsegs,fents,0xfffffff00a709f00)
print('final entry',eid,'seg',seg[0],hex(seg[1]))
rsegs_c=entry_segs(ref,rents,eid)
fsegs_c=entry_segs(fin,fents,eid)
def get(segs,name):
    for s in segs:
        if s[0]==name: return s
    return None
fs=get(fsegs_c,'__TEXT_EXEC'); rs=get(rsegs_c,'__TEXT_EXEC')
print('final text',hex(fs[1]),hex(fs[3]),'ref text',hex(rs[1]),hex(rs[3]))
delta=fs[1]-rs[1]
print('delta',hex(delta))
pc=0xfffffff00a709f00
refpc=pc-delta
off=rs[3]+(refpc-rs[1])-4
w,=struct.unpack_from('<I',ref,off)
imm=w&0x3FFFFFF
if imm & (1<<25): imm-=(1<<26)
tgt=(refpc-4+(imm<<2))&0xFFFFFFFFFFFFFFFF
print('ref BL at',hex(refpc-4),'word',hex(w),'target',hex(tgt))
oeid,oseg=find_owner(ref,rsegs,rents,tgt)
print('reference target owned by',oeid,oseg[0] if oseg else None)