import struct
d=bytearray(open('/mnt/g/ios26/kernel_tramp7.macho','rb').read())
sym=0xfffffff00b093ff0
va2fo=None
def parse(d, base):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', d, base)
    off=base+32; segs=[]; ents=[]
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II', d, off)
        if cmd==0x19:
            name=d[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
            va,vs,fo,fs=struct.unpack_from('<QQQQ', d, off+24)
            prot=struct.unpack_from('<I',d,off+60)[0]
            segs.append((name,va,vs,fo,fs,prot))
        elif cmd==0x80000035:
            vmaddr,fileoff=struct.unpack_from('<QQ', d, off+8)
            ents.append((vmaddr,fileoff))
        off+=cmdsize
    return segs,ents
segs,ents=parse(d,0)
for vm,ff in ents:
    s2,_=parse(d,ff)
    for name,sva,vs,segfo,fs,prot in s2:
        if sva<=sym<sva+vs: va2fo=segfo+(sym-sva); break
    if va2fo: break
print('fileoff',hex(va2fo))
struct.pack_into('<I',d,va2fo,0x52800000)
struct.pack_into('<I',d,va2fo+4,0xD65F03C0)
open('/mnt/g/ios26/kernel_tramp11.macho','wb').write(bytes(d))
print('wrote tramp11')