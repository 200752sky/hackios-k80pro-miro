import struct
d=bytearray(open('/mnt/g/ios26/kernel_tramp13.macho','rb').read())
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
allsegs=list(segs)
for vm,f in ents:
    s2,_=parse(d,f)
    allsegs+=s2
def va2fo(va):
    for nm,sva,vs,segfo,fs,prot in allsegs:
        if sva<=va<sva+vs: return segfo+(va-sva)
    return None
NOP=0xD503201F
for va in (0xfffffff00a72dcb0, 0xfffffff00a72dcc4):
    fo=va2fo(va)
    old=struct.unpack_from('<I',d,fo)[0]
    print(hex(va),'fo',hex(fo),'old',hex(old))
    struct.pack_into('<I',d,fo,NOP)
open('/mnt/g/ios26/kernel_tramp15.macho','wb').write(bytes(d))
print('wrote tramp15')