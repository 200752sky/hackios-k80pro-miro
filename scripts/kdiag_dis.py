import struct
d=open('/mnt/g/ios26/kernel_kdiag.macho','rb').read()
def parse(d, base):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', d, base)
    off=base+32; segs=[]; ents=[]
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II', d, off)
        if cmd==0x19:
            name=d[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
            va,vs,fo,fs=struct.unpack_from('<QQQQ', d, off+24)
            segs.append((name,va,vs,fo,fs))
        elif cmd==0x80000035:
            ents.append((struct.unpack_from('<Q',d,off+8)[0], struct.unpack_from('<Q',d,off+16)[0]))
        off+=cmdsize
    return segs,ents
segs,ents=parse(d,0)
va=0xfffffff00b03c5e4
found=None
for vm,f in ents:
    s2,_=parse(d,f)
    for name,sva,vs,segfo,fs in s2:
        if sva<=va<sva+vs:
            found=(name,sva,vs,segfo,fs); break
    if found: break
print('found',found[0] if found else None,[hex(x) if isinstance(x,int) else x for x in found] if found else '')
if found:
    name,sva,vs,segfo,fs=found
    fo=segfo+(va-sva)
    print('fo',hex(fo))
    start=fo-0x100
    open('/mnt/g/ios26/kdiag_crash.bin','wb').write(d[start:fo+0x40])
    print('adjust-vma',hex(va-0x100))