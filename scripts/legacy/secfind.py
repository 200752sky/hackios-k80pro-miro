import struct
d=open('/mnt/g/ios26/kernel_tramp18.macho','rb').read()
def parse_entry(d, base):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', d, base)
    off=base+32; segs=[]; ents=[]; secs=[]
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II', d, off)
        if cmd==0x19:
            name=d[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
            va,vs,fo,fs=struct.unpack_from('<QQQQ', d, off+24)
            segs.append((name,va,vs,fo,fs))
        elif cmd==0x80000035:
            ents.append((struct.unpack_from('<Q',d,off+8)[0], struct.unpack_from('<Q',d,off+16)[0]))
        elif cmd==0x19 and False: pass
        off+=cmdsize
    return segs,ents
def sections(d, base):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', d, base)
    off=base+32; out=[]
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II', d, off)
        if cmd==0x19:
            segname=d[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
            nsects=struct.unpack_from('<I',d,off+64)[0]
            s=off+72
            for j in range(nsects):
                sn=d[s:s+16].split(b'\x00')[0].decode(errors='replace')
                sg=d[s+16:s+32].split(b'\x00')[0].decode(errors='replace')
                addr,size=struct.unpack_from('<QQ',d,s+32)
                foff=struct.unpack_from('<I',d,s+48)[0]
                out.append((sg,sn,addr,size,foff))
                s+=80
        elif cmd==0x80000035:
            pass
        off+=cmdsize
    return out
segs,ents=parse_entry(d,0)
kern_entry=[e for e in ents if e[0]==0xfffffff007584000][0]
ks,ke=parse_entry(d,kern_entry[1])
print('kernel entry segments:',[(n,hex(va),hex(vs),hex(fo),hex(fs)) for n,va,vs,fo,fs in ks])
secs=sections(d,kern_entry[1])
for sg,sn,addr,size,foff in secs:
    if 'static' in sn or 'thread_starts' in sn:
        print('SEC',sg,sn,'addr',hex(addr),'size',hex(size),'fileoff',hex(foff))
print('DONE')