import struct
d=open('/mnt/g/ios26/kernel_kdiag8.macho','rb').read()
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
print('seg_count',seg_count,[hex(x) for x in offs])
stop=None; total_pages=0; total_sites=0
for si,so in enumerate(offs):
    if so==0: continue
    p=base+so
    size,page_size,pfmt,segoff,max_valid,page_count=struct.unpack_from('<IHHQIH',d,p)
    if pfmt not in (8,11): stop=(si,None,'pfmt'); break
    starts=struct.unpack_from('<%dH'%page_count,d,p+22)
    for pg,st in enumerate(starts):
        if st==0xFFFF: continue
        if st & 0x8000: stop=(si,pg,'multi',hex(st)); break
        off=st; sites=0
        while True:
            va=kc+segoff+pg*page_size+off
            fo=va2fo(va)
            if fo is None or fo+8>len(d): stop=(si,pg,'unmapped',hex(va)); break
            raw,=struct.unpack_from('<Q',d,fo)
            lvl=(raw>>30)&3
            if lvl!=0: stop=(si,pg,'level',lvl,hex(va),hex(raw)); break
            sites+=1
            nxt=(raw>>51)&0xFFF
            if nxt==0: break
            off+=nxt*4
            if sites>50000: stop=(si,pg,'runaway',sites); break
        total_sites+=sites
        if stop: break
        total_pages+=1
    if stop: break
print('STOP',stop) if stop else print('no stop')
print('pages',total_pages,'sites',total_sites)