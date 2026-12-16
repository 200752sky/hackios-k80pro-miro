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
print('top segs:')
for s in segs: print(' ',s[0],hex(s[1]),hex(s[2]),hex(s[3]),hex(s[4]))
kc=0xfffffff007004000
loc=0xfffffff007c94374
# top-level __DATA_CONST
for name,va,vs,fo,fs in segs:
    if va<=loc<va+vs:
        print('loc in',name,'va',hex(va),'vsize',hex(vs),'fileoff',hex(fo),'filesize',hex(fs))
        fo_chain=fo+(loc-va)
        print('fileoff for loc',hex(fo_chain))
        print('bytes',d[fo_chain:fo_chain+32].hex())
        print('ascii',repr(d[fo_chain:fo_chain+32]))
# fixup table seg2 page2 start
dataoff=fix[0]
ver,starts_off,imp_off,sym_off,imp_count,imp_fmt,sym_fmt=struct.unpack_from('<7I',d,dataoff)
base=dataoff+starts_off
seg_count,=struct.unpack_from('<I',d,base)
offs=struct.unpack_from('<%dI'%seg_count,d,base+4)
print('seg_count',seg_count,'offs',[hex(x) for x in offs])
si=2; p=base+offs[si]
size,page_size,pfmt,segoff,max_valid,page_count=struct.unpack_from('<IHHQIH',d,p)
starts=struct.unpack_from('<%dH'%page_count,d,p+22)
print('seg2 pfmt',pfmt,'page_size',page_size,'segoff',hex(segoff),'pages',page_count)
print('page2 start',hex(starts[2]),'page0',hex(starts[0]),'page1',hex(starts[1]),'page3',hex(starts[3]))
chain_va=kc+segoff+2*page_size+starts[2]
print('chain_va',hex(chain_va))
fo2=None
for name,va,vs,fo,fs in segs:
    if va<=chain_va<va+vs: fo2=fo+(chain_va-va); break
print('chain fileoff',hex(fo2) if fo2 else None,'bytes',d[fo2:fo2+32].hex() if fo2 else '')