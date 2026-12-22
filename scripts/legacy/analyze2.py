import struct
def parse(d, base):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', d, base)
    off=base+32; out={'base':base,'segs':[],'fixups':None,'entries':[]}
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II', d, off)
        if cmd==0x19:
            segname=d[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
            va,vs,fo,fs=struct.unpack_from('<QQQQ', d, off+24)
            nsects=struct.unpack_from('<I', d, off+64)[0]
            seg={'name':segname,'va':va,'vs':vs,'fo':fo,'fs':fs,'sects':[]}
            so=off+72
            for s in range(nsects):
                sn=d[so:so+16].split(b'\x00')[0].decode(errors='replace')
                sg=d[so+16:so+32].split(b'\x00')[0].decode(errors='replace')
                addr,size,sgoff=struct.unpack_from('<QQI', d, so+32)
                seg['sects'].append((sg,sn,addr,size,sgoff))
                so+=80
            out['segs'].append(seg)
        elif cmd==0x80000034:
            dataoff,datasize=struct.unpack_from('<II', d, off+8)
            out['fixups']=(base+dataoff,datasize)
        elif cmd==0x80000035:
            vmaddr,fileoff=struct.unpack_from('<QQ', d, off+8)
            name=d[off+32:d.find(b'\x00',off+32)].decode(errors='replace')
            out['entries'].append((name,vmaddr,fileoff))
        off+=cmdsize
    return out
for path,label in [('/mnt/g/ios26/boot26_kernel.macho','BUILT'),('/home/g12233/UniXNU-main/out/ipsw/23F84/kernelcache.decompressed','APPLE')]:
    d=open(path,'rb').read()
    top=parse(d,0)
    ent=None
    for e in top['entries']:
        if e[0]=='com.apple.kernel': ent=e; break
    sub=parse(d, ent[2])
    print('===',label,'com.apple.kernel at',hex(ent[2]))
    for seg in sub['segs']:
        for sg,sn,addr,size,sgoff in seg['sects']:
            if sn in ('__static_ifinit','__static_if'):
                print(' sect',seg['name'],sn,'va',hex(addr),'size',size,'raw_off_field',hex(sgoff),'seg_fo',hex(seg['fo']))
                if size and size<=64:
                    start=sgoff
                    vals=[struct.unpack_from('<Q',d,start+i)[0] for i in range(0,size,8)]
                    print('  values',[hex(v) for v in vals])
    if top['fixups']:
        fo,fs=top['fixups']
        hdr=struct.unpack_from('<7I',d,fo)
        print(' fixups hdr',[hex(x) for x in hdr])
PY2_MARK