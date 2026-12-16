import struct
d=open('/mnt/g/ios26/kernel_kdiag7.macho','rb').read()
def parse(dd, base):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', dd, base)
    off=base+32; segs=[]; ents=[]; fix=None
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II', dd, off)
        if cmd==0x19:
            name=dd[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
            va,vs,fo,fs=struct.unpack_from('<QQQQ', dd, off+24)
            segs.append((name,va,vs,fo,fs))
        elif cmd==0x80000034: fix=struct.unpack_from('<II',dd,off+8)
        elif cmd==0x80000035:
            ents.append((struct.unpack_from('<Q',dd,off+8)[0], struct.unpack_from('<Q',dd,off+16)[0]))
        off+=cmdsize
    return segs,ents,fix
segs,ents,fix=parse(d,0)
kc=0xfffffff007004000
def va2fo(va):
    for name,sva,vs,fo,fs in segs:
        if sva<=va<sva+vs: return fo+(va-sva)
    return None
dataoff=fix[0]
ver,starts_off,*_=struct.unpack_from('<7I',d,dataoff)
base=dataoff+starts_off
seg_count,=struct.unpack_from('<I',d,base)
offs=struct.unpack_from('<%dI'%seg_count,d,base+4)
si=2; p=base+offs[si]
size,page_size,pfmt,segoff,max_valid,page_count=struct.unpack_from('<IHHQIH',d,p)
print('page_size',page_size,'segoff',hex(segoff),'pages',page_count)
starts=struct.unpack_from('<%dH'%page_count,d,p+22)
off=starts[2]
print('start offset',hex(off))
for i in range(30):
    va=kc+segoff+2*page_size+off
    fo=va2fo(va)
    raw,=struct.unpack_from('<Q',d,fo) if fo is not None else (0,)
    lvl=(raw>>30)&3
    nxt=(raw>>51)&0xFFF
    print(i,'off',hex(off),'va',hex(va),'raw',hex(raw),'lvl',lvl,'next',nxt)
    if lvl!=0: print('STOP level'); break
    if nxt==0: print('END'); break
    off+=nxt*4