import struct
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel/kernel.macho'
d=open(K,'rb').read()
magic,_,_,ft,nc,_,_=struct.unpack_from('<IIIIIII',d,0)
off=32; segs=[]
for i in range(nc):
    cmd,cmdsize=struct.unpack_from('<II',d,off)
    if cmd==0x19:
        segname=d[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
        va,vs,fo,fs=struct.unpack_from('<QQQQ',d,off+24); segs.append((segname,va,vs,fo,fs))
    off+=cmdsize
km=0xfffffff00b5d8b80
cands=[s for s in segs if s[1]<=km<s[1]+s[2]]
print('candidates', [(n,hex(v),hex(vs),hex(fo),hex(fs)) for n,v,vs,fo,fs in cands])
for n,v,vs,fo,fs in cands:
    o=fo+(km-v)
    print(n,'fileoff',hex(o),'bytes',d[o-32:o+64].hex())
    j=d.find(b'com.apple.iokit.IOStorageFamily', max(0,o-0x200), o+0x200)
    print('name nearby at', hex(j) if j>=0 else None)
    if j>=0:
        base=j-16
        print('struct base', hex(base))
        print('words', [hex(x) for x in struct.unpack_from('<QQQQQQQQ',d,base)])
        print('ver bytes', d[base+80:base+96])