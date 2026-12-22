import struct
d=open('/mnt/g/ios26/kernel_tramp18.macho','rb').read()
# top-level parse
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
            fix=struct.unpack_from('<II', d, off+8)  # dataoff,datasize
        elif cmd==0x80000035:
            ents.append((struct.unpack_from('<Q',d,off+8)[0], struct.unpack_from('<Q',d,off+16)[0]))
        off+=cmdsize
    return segs,ents,fix
segs,ents,fix=parse(d,0)
print('top segs:')
for s in segs: print(' ',s[0],hex(s[1]),hex(s[3]))
print('fix',fix)
fo=fix[0]
starts_off,=struct.unpack_from('<I',d,fo)
seg_count,=struct.unpack_from('<I',d,fo+4)
base=fo+starts_off
print('starts_off',hex(starts_off),'seg_count',seg_count)
seg_offsets=struct.unpack_from('<%dI'%seg_count,d,base+4)
print('seg_offsets',[hex(x) for x in seg_offsets])
def kc_base():
    # kc_mh = VM_KERNEL_LINK_ADDRESS + slide; link addr 0xfffffff007004000
    return 0xfffffff007004000
visited=set(); entries=[]
for si,so in enumerate(seg_offsets):
    if so==0: continue
    p=base+so
    size,page_size,pfmt,segoff,max_valid,page_count=struct.unpack_from('<IHHQIH',d,p)
    print('seg',si,'size',size,'page',page_size,'pfmt',pfmt,'segoff',hex(segoff),'pages',page_count)
    starts=struct.unpack_from('<%dH'%page_count,d,p+22)
    for pg,st in enumerate(starts):
        if st==0xFFFF or (st&0x8000): continue
        off=st
        while True:
            va=segoff+pg*page_size+off
            if va+8>len(d): break
            raw,=struct.unpack_from('<Q',d,va)
            entries.append((va,raw,si,pg))
            visited.add(va)
            nxt=(raw>>51)&0xFFF
            if nxt==0: break
            off+=nxt*4
            if off>=page_size: break
print('total entries',len(entries))
# static_ifinit slots: find from earlier: file 0x5517a90 => top-level? va = ?
# find __static_ifinit by scanning for section names in entry? skip; use known VA from summary: 0xfffffff00c51ba90 was old kernel; for this kernel recompute via file 0x5517a90 mapping top seg
va_static=0xfffffff007004000 + (0x5517a90 - 0x545c000)  # if in __BOOTDATA style mapping unknown
print('guess static va',hex(va_static))
# instead: find slots with target 0xa78efb8 (from earlier decode)
cands=[(va,raw) for va,raw,si,pg in entries if (raw & 0x3FFFFFFF)==0xa78efb8 or (raw & 0x3FFFFFFF)==0xa83e15c]
for va,raw in cands[:6]: print('cand slot fileoff',hex(va),'raw',hex(raw),'auth',(raw>>63)&1,'key',(raw>>49)&3,'div',(raw>>32)&0xFFFF,'addrDiv',(raw>>48)&1)
print('DONE')