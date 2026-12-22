import struct
d=open('/mnt/g/ios26/kernel_kdiag.macho','rb').read()
def parse(d, base):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', d, base)
    off=base+32; segs=[]; ents=[]; fix=None
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II', d, off)
        if cmd==0x19:
            name=d[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
            va,vs,fo,fs=struct.unpack_from('<QQQQ', d, off+24)
            segs.append((name,va,vs,fo,fs))
        elif cmd==0x80000034: fix=struct.unpack_from('<II',d,off+8)
        elif cmd==0x80000035:
            ents.append((struct.unpack_from('<Q',d,off+8)[0], struct.unpack_from('<Q',d,off+16)[0]))
        off+=cmdsize
    return segs,ents,fix
segs,ents,fix=parse(d,0)
kc_mh=0xfffffff007004000
def va2fo(va):
    for nm,sva,vs,fo,fs in segs:
        if sva<=va<sva+vs: return fo+(va-sva)
    for vm,f in ents:
        s2,_=parse(d,f)
        for nm,sva,vs,fo,fs in s2:
            if sva<=va<sva+vs: return fo+(va-sva)
    return None
dataoff=fix[0]
ver,starts_off,imp_off,sym_off,imp_count,imp_fmt,sym_fmt=struct.unpack_from('<7I',d,dataoff)
base=dataoff+starts_off
seg_count,=struct.unpack_from('<I',d,base)
seg_offsets=struct.unpack_from('<%dI'%seg_count,d,base+4)
print('seg_count',seg_count,'offs',[hex(x) for x in seg_offsets])
stop=None
processed=[]
for si,so in enumerate(seg_offsets):
    if so==0: continue
    p=base+so
    size,page_size,pfmt,segoff,max_valid,page_count=struct.unpack_from('<IHHQIH',d,p)
    print('seg',si,'pfmt',pfmt,'pages',page_count,'segoff',hex(segoff))
    if pfmt not in (8,11):
        stop=(si,None,'badpfmt',pfmt); break
    starts=struct.unpack_from('<%dH'%page_count,d,p+22)
    for pg,st in enumerate(starts):
        if st==0xFFFF: continue
        if st & 0x8000:
            stop=(si,pg,'multi',st); break
        off=st
        while True:
            va=kc_mh+segoff+pg*page_size+off
            fo=va2fo(va)
            if fo is None or fo+8>len(d):
                stop=(si,pg,'unmapped-chain',hex(va)); break
            raw,=struct.unpack_from('<Q',d,fo)
            lvl=(raw>>30)&3
            if lvl!=0:
                stop=(si,pg,'cacheLevel',lvl,hex(va)); break
            nxt=(raw>>51)&0xFFF
            if nxt==0: break
            off+=nxt*4
        if stop: break
        processed.append((si,pg))
    if stop: break
print('STOP',stop)
print('processed pages count',len(processed))
# check where BOOTDATA seg9 page for static_ifinit was
print('last processed',processed[-3:] if processed else None)