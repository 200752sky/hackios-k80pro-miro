import struct, plistlib
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel/kernel.macho'
d=open(K,'rb').read()
magic,_,_,ft,nc,_,_=struct.unpack_from('<IIIIIII',d,0)
off=32; found=None
for i in range(nc):
    cmd,cmdsize=struct.unpack_from('<II',d,off)
    if cmd==0x19:
        segname=d[off+8:off+24].split(b'\x00')[0].decode(); nsects=struct.unpack_from('<I',d,off+64)[0]
        so=off+72
        for s in range(nsects):
            sect=d[so:so+16].split(b'\x00')[0].decode()
            addr,size,offset=struct.unpack_from('<QQI',d,so+32)
            if sect=='__PRELINK_INFO': found=(addr,size,offset)
            so+=80
    off+=cmdsize
print('prelink info', found)
if found:
    a,size,offset=found
    blob=d[offset:offset+size]
    try:
        info=plistlib.loads(blob)
        print('type', type(info), 'count', len(info))
        keys=list(info.keys()) if isinstance(info,dict) else []
        print('keys sample', keys[:5])
        items = info.get('_PrelinkInfoDictionary') if isinstance(info,dict) else None
        print('items', type(items), len(items) if items else None)
        for e in (items or []):
            ident=e.get('CFBundleIdentifier','?')
            if e.get('AppleSecurityExtension'):
                print('SECEXT', ident)
    except Exception as ex:
        print('plist err', ex, blob[:40])