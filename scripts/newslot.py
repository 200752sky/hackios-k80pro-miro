import struct
d=open('/mnt/g/ios26/kernel_kdiag.macho','rb').read()
def parse(d, base):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', d, base)
    off=base+32; segs=[]; ents=[]; secs=[]
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II', d, off)
        if cmd==0x19:
            name=d[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
            va,vs,fo,fs=struct.unpack_from('<QQQQ', d, off+24)
            nsects=struct.unpack_from('<I',d,off+64)[0]
            segs.append((name,va,vs,fo,fs))
            s=off+72
            for j in range(nsects):
                sn=d[s:s+16].split(b'\x00')[0].decode(errors='replace')
                sg=d[s+16:s+32].split(b'\x00')[0].decode(errors='replace')
                addr,size=struct.unpack_from('<QQ',d,s+32)
                foff=struct.unpack_from('<I',d,s+48)[0]
                secs.append((sg,sn,addr,size,foff))
                s+=80
        elif cmd==0x80000035:
            ents.append((struct.unpack_from('<Q',d,off+8)[0], struct.unpack_from('<Q',d,off+16)[0]))
        off+=cmdsize
    return segs,ents,secs
segs,ents,_=parse(d,0)
kern=[e for e in ents if e[0]==0xfffffff007584000]
print('kern entries',len(kern))
if kern:
    ks,_,kss=parse(d,kern[0][1])
    for sg,sn,addr,size,foff in kss:
        if 'static' in sn or 'thread' in sn:
            print('SECTION',sg,sn,hex(addr),hex(size),hex(foff))
            raw=d[foff:foff+16]
            for off in range(0,min(size,16),8):
                v,=struct.unpack_from('<Q',d,foff+off)
                print(' slot',hex(addr+off),hex(v),'auth',(v>>63)&1,'key',(v>>49)&3,'div',(v>>32)&0xFFFF)
else:
    # maybe entry header va differs; print all entries
    print([hex(v) for v,f in ents[:34]])