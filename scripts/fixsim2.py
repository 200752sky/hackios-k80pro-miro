import struct
d=open('/mnt/g/ios26/kernel_tramp18.macho','rb').read()
def parse(d, base):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', d, base)
    off=base+32; segs=[]; ents=[]; fix=None
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II', d, off)
        if cmd==0x19:
            name=d[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
            va,vs,fo,fs=struct.unpack_from('<QQQQ', d, off+24)
            segs.append((name,va,vs,fo,fs))
        elif cmd==0x80000034:
            fix=struct.unpack_from('<II', d, off+8)
        elif cmd==0x80000035:
            ents.append((struct.unpack_from('<Q',d,off+8)[0], struct.unpack_from('<Q',d,off+16)[0]))
        off+=cmdsize
    return segs,ents,fix
segs,ents,fix=parse(d,0)
print('top segs:')
for nm,va,vs,fo,fs in segs: print(' ',nm,'va',hex(va),'vsize',hex(vs),'fo',hex(fo),'fsize',hex(fs))
fo=fix[0]
ver,starts_off,imports_off,symbols_off,imports_count,imports_format,symbols_format=struct.unpack_from('<7I',d,fo)
print('fix hdr ver',ver,'starts_off',hex(starts_off),'imports',imports_count,imports_format)
base=fo+starts_off
seg_count,=struct.unpack_from('<I',d,base)
seg_offsets=struct.unpack_from('<%dI'%seg_count,d,base+4)
print('seg_count',seg_count,'offsets',[hex(x) for x in seg_offsets])
allentries=[]; visited=set()
for si,so in enumerate(seg_offsets):
    if so==0: continue
    p=base+so
    size,page_size,pfmt,segoff,max_valid,page_count=struct.unpack_from('<IHHQIH',d,p)
    starts=struct.unpack_from('<%dH'%page_count,d,p+22)
    print('seg',si,'size',size,'page',page_size,'pfmt',pfmt,'segoff',hex(segoff),'pages',page_count)
    for pg,st in enumerate(starts):
        if st==0xFFFF or (st&0x8000): continue
        off=st
        while True:
            va=segoff+pg*page_size+off
            if va+8>len(d): break
            raw,=struct.unpack_from('<Q',d,va)
            allentries.append((va,raw,si,pg))
            visited.add(va)
            nxt=(raw>>51)&0xFFF
            if nxt==0: break
            off+=nxt*4
            if off>=page_size: break
print('total entries',len(allentries))
cands=[(va,raw) for va,raw,si,pg in allentries if (raw>>63)&1]
print('auth entries',len(cands))
for va,raw in cands[:5]: print(' auth slot va',hex(va),'raw',hex(raw),'target',hex(raw&0x3FFFFFFF),'key',(raw>>49)&3,'div',(raw>>32)&0xFFFF,'addrDiv',(raw>>48)&1,'level',(raw>>30)&3)
print('DONE')