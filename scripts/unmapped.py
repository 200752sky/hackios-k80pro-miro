import struct, json
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel'
kd=open(K+'/kernel.macho','rb').read()
rep=json.load(open(K+'/kernel.json'))
def parse(dd, base):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', dd, base)
    off=base+32; segs=[]; ents=[]
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II', dd, off)
        if cmd==0x19:
            name=dd[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
            va,vs,fo,fs=struct.unpack_from('<QQQQ', dd, off+24); segs.append((name,va,vs,fo,fs))
        elif cmd==0x80000035:
            ents.append((struct.unpack_from('<Q',dd,off+8)[0], struct.unpack_from('<Q',dd,off+16)[0]))
        off+=cmdsize
    return segs,ents
segs,ents=parse(kd,0)
def va2fo(va):
    for name,sva,vs,fo,fs in segs:
        if sva<=va<sva+vs: return fo+(va-sva)
    for vm,f in ents:
        s2,_=parse(kd,f)
        for name,sva,vs,fo,fs in s2:
            if sva<=va<sva+vs: return fo+(va-sva)
    return None
pc=0xfffffff00a709f00
fo=va2fo(pc-4)
w,=struct.unpack_from('<I',kd,fo)
imm=w&0x3FFFFFF
if imm & (1<<25): imm-=(1<<26)
tgt=(pc-4+(imm<<2))&0xFFFFFFFFFFFFFFFF
print('BL at',hex(pc-4),'word',hex(w),'target',hex(tgt))
print('json keys',list(rep.keys())[:10])
for k in ('missing','stubbed'):
    d=rep.get(k)
    if not d: continue
    print(k,'type',type(d),'len',len(d))
    if isinstance(d, dict):
        it=list(d.items())[:3]; print(' sample',it)