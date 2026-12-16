import struct, plistlib
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel/kernel.macho'
d=open(K,'rb').read()
# segment map + prelink info section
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
print('prelink', hex(prelink[0]), hex(prelink[1]), hex(prelink[2]))
blob=d[prelink[2]:prelink[2]+prelink[1]]
end=d.find(b'</plist>', prelink[2])
blob=d[prelink[2]:end+len(b'</plist>')]
info=plistlib.loads(blob)
items=info.get('_PrelinkInfoDictionary') or info
def vatoff(va):
    for n,v,s,fo,fs in segs:
        if v<=va<v+s: return fo+(va-v), n
    return None, None
for e in items:
    if e.get('CFBundleIdentifier')=='com.apple.iokit.IOStorageFamily':
        print('entry keys', [k for k in e.keys()])
        koff=e.get('_PrelinkKmodInfo'); print('kmodinfo value', koff, type(koff))
        load=e.get('_PrelinkExecutableLoadAddr'); print('loadaddr', hex(load) if isinstance(load,int) else load)
        break