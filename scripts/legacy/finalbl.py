import struct, json
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel'
d=open(K+'/kernel.macho','rb').read()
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
pc=0xfffffff00a6f94c4
fo=None
for e,fo2 in ents:
    s2,_=parse(d,fo2)
    for name,sva,vs,o,fs in s2:
        if sva<=pc<sva+vs:
            fo=o+(pc-sva); print('entry',e,name)
if fo:
    w,=struct.unpack_from('<I',d,fo-4)
    imm=w&0x3FFFFFF
    if imm & (1<<25): imm-=(1<<26)
    tgt=(pc-4+(imm<<2))&0xFFFFFFFFFFFFFFFF
    print('final BL word',hex(w),'target',hex(tgt))
rep=json.load(open(K+'/kernel.json'))
slide=int(rep['collection_slide'],0)
for owner,targets in rep['stubbed'].items():
    for a in targets:
        out=int(a,16)
        if out==tgt: print('stub record found',owner,a)
        if out-slide==tgt: print('raw match',owner,a)