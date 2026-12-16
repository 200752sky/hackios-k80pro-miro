import struct
def parse(d, base):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', d, base)
    off=base+32; segs=[]; ents=[]; fixups=None
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II', d, off)
        if cmd==0x19:
            segname=d[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
            va,vs,fo,fs=struct.unpack_from('<QQQQ', d, off+24)
            nsects=struct.unpack_from('<I', d, off+64)[0]
            secs=[]; so=off+72
            for s in range(nsects):
                sn=d[so:so+16].split(b'\x00')[0].decode(errors='replace')
                sg=d[so+16:so+32].split(b'\x00')[0].decode(errors='replace')
                addr,size,soff=struct.unpack_from('<QQI', d, so+32)
                secs.append((sg,sn,addr,size,soff)); so+=80
            segs.append((segname,va,vs,fo,fs,secs))
        elif cmd==0x80000034:
            dataoff,datasize=struct.unpack_from('<II', d, off+8); fixups=(dataoff,datasize)
        elif cmd==0x80000035:
            vmaddr,fileoff=struct.unpack_from('<QQ', d, off+8)
            name=d[off+32:d.find(b'\x00',off+32)].decode(errors='replace')
            ents.append((name,vmaddr,fileoff))
        off+=cmdsize
    return segs,ents,fixups
for path,label in [('/mnt/g/ios26/boot26_kernel.macho','OLD'),('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel/kernel.macho','NEW')]:
    d=open(path,'rb').read()
    segs,ents,fix=parse(d,0)
    print('===',label,'entries',len(ents),'fixups',fix)
    ent=[e for e in ents if e[0]=='com.apple.kernel'][0]
    subsegs,_,subfix=parse(d,ent[2])
    for segname,va,vs,fo,fs,secs in subsegs:
        for sg,sn,addr,size,soff in secs:
            if 'thread' in sn or 'fixup' in sn or sn in ('__static_ifinit',):
                print(' ',segname,sn,'addr',hex(addr),'size',size,'off',hex(soff))
    # look for __thread_starts across all entries
    cnt=0
    for e in ents:
        ss,_,_=parse(d,e[2])
        for segname,va,vs,fo,fs,secs in ss:
            for sg,sn,addr,size,soff in secs:
                if 'thread' in sn: cnt+=1
    print(' total thread sections',cnt)