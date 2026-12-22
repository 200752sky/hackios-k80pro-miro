import struct, plistlib
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel/kernel.macho'
d=open(K,'rb').read()
magic,_,_,ft,nc,_,_=struct.unpack_from('<IIIIIII',d,0)
off=32; segs=[]; prelink=None
for i in range(nc):
    cmd,cmdsize=struct.unpack_from('<II',d,off)
    if cmd==0x19:
        segname=d[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
        va,vs,fo,fs=struct.unpack_from('<QQQQ',d,off+24)
        nsects=struct.unpack_from('<I',d,off+64)[0]
        segs.append((segname,va,vs,fo,fs))
        so=off+72
        for s in range(nsects):
            sect=d[so:so+16].split(b'\x00')[0].decode(errors='replace')
            addr,size,offset=struct.unpack_from('<QQI',d,so+32)
            if sect=='__info': prelink=(addr,size,offset)
            so+=80
    off+=cmdsize
end=d.find(b'</plist>', prelink[2])
info=plistlib.loads(d[prelink[2]:end+len(b'</plist>')])
items=info.get('_PrelinkInfoDictionary') or info
M=(1<<64)-1
for e in items:
    if e.get('CFBundleIdentifier')=='com.apple.iokit.IOStorageFamily':
        for k in ('_PrelinkKmodInfo','_PrelinkExecutableLoadAddr','_PrelinkExecutableSourceAddr','_PrelinkExecutableSize'):
            v=e.get(k); print(k, hex(v & M) if isinstance(v,int) else v)