import struct
path='/mnt/g/ios26/boot26_kernel.macho'
d=open(path,'rb').read()
magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII',d,0)
off=32; segs={}; fix=None
for i in range(nc):
    cmd,cmdsize=struct.unpack_from('<II',d,off)
    if cmd==0x19:
        sn=d[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
        va,vs,fo,fs=struct.unpack_from('<QQQQ',d,off+24)
        segs[sn]=(va,vs,fo,fs)
    elif cmd==0x80000034:
        fix=struct.unpack_from('<II',d,off+8)
    off+=cmdsize
dataoff=fix[0]
ver,starts_off,*_=struct.unpack_from('<7I',d,dataoff)
base=dataoff+starts_off
seg_count,=struct.unpack_from('<I',d,base)
offs=struct.unpack_from('<%dI'%seg_count,d,base+4)
so=offs[9]; p=base+so
size,page_size,pfmt,segoff,max_valid,page_count=struct.unpack_from('<IHHQIH',d,p)
starts=struct.unpack_from('<%dH'%page_count,d,p+22)
print('seg9 page_size',page_size,'pages',page_count)
for pg in range(44,47):
    st=starts[pg]
    print('page',pg,'start',hex(st))
pg=46; st=starts[pg]
if st!=0xFFFF:
    off2=st; seen=[]
    while True:
        fo=segoff+pg*page_size+off2
        raw,=struct.unpack_from('<Q',d,fo)
        seen.append((off2,raw))
        nxt=(raw>>51)&0xFFF
        if nxt==0: break
        off2+=nxt*4
        if off2>=page_size:
            print('crosses page at',hex(off2)); break
    print('page46 sites',len(seen))
    for o,v in seen:
        print('  ',hex(o),hex(v),'auth',(v>>63)&1,'key',(v>>49)&3,'div',(v>>32)&0xFFFF)
    for want in (0x3a90,0x3a98):
        print('slot',hex(want),'present',any(o==want for o,_ in seen))