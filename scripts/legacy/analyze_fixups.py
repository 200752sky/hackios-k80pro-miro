import struct, sys
def parse_macho(d, base, label, depth=0):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', d, base)
    off=base+32; info={'base':base,'segs':[],'fixups':None,'entries':[]}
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
                addr,size,offset=struct.unpack_from('<QQI', d, so+32)
                seg['sects'].append((sg,sn,addr,size,offset))
                so+=80
            info['segs'].append(seg)
        elif cmd==0x80000034:
            dataoff,datasize=struct.unpack_from('<II', d, off+8)
            info['fixups']=(base+dataoff,datasize)
        elif cmd==0x80000035:
            vmaddr,fileoff=struct.unpack_from('<QQ', d, off+8)
            name=d[off+32:d.find(b'\x00',off+32)].decode(errors='replace')
            info['entries'].append((name,vmaddr,fileoff))
        off+=cmdsize
    return info

for path,label in [('/mnt/g/ios26/boot26_kernel.macho','BUILT'),('/home/g12233/UniXNU-main/out/ipsw/23F84/kernelcache.decompressed','APPLE')]:
    d=open(path,'rb').read()
    m=parse_macho(d,0,label)
    print('===',label,'entries',len(m['entries']),'fixups',m['fixups'])
    # find com.apple.kernel entry
    ent=None
    for name,vmaddr,fileoff in m['entries']:
        if name=='com.apple.kernel': ent=(name,vmaddr,fileoff); break
    if not ent:
        # APPLE kernelcache might be single fileset named com.apple.kernel or different
        ent=m['entries'][0] if m['entries'] else None
    print('entry',ent)
    sub=parse_macho(d, ent[2], label+'/sub')
    for seg in sub['segs']:
        for sg,sn,addr,size,offset in seg['sects']:
            if sn=='__static_ifinit' or sn=='__static_if':
                print('sect',seg['name'],sg,sn,'addr',hex(addr),'size',size,'fileoff',hex(sub['base']+offset) if offset else None)
    print('sub fixups',sub['fixups'])
PY_DONE_MARKER