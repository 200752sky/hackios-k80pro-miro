import struct
d=bytearray(open('/mnt/g/ios26/kernel_kdiag.macho','rb').read())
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
va=0xfffffff00b03c5bc
fo=None
for vm,f in ents:
    s2,_=parse(d,f)
    for name,sva,vs,segfo,fs in s2:
        if sva<=va<sva+vs: fo=segfo+(va-sva); print('seg',name,'fo',hex(fo)); break
    if fo: break
print('old',hex(struct.unpack_from('<I',d,fo)[0]))
struct.pack_into('<I',d,fo,0x52800000)
struct.pack_into('<I',d,fo+4,0xD65F03C0)
open('/mnt/g/ios26/kernel_kdiag3.macho','wb').write(bytes(d))
print('patched PE_parse_boot_argn_internal ret0')