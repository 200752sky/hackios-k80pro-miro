import struct
def analyze(path,label,entry_fileoff,entry_va,bo_data_fo):
    d=open(path,'rb').read()
    # top-level fixups
    nc=struct.unpack_from('<I',d,16)[0]; off=32; fx=None; ents=[]
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II',d,off)
        if cmd==0x80000034:
            dataoff,datasize=struct.unpack_from('<II',d,off+8); fx=(dataoff,datasize)
        elif cmd==0x80000035:
            vmaddr,fileoff=struct.unpack_from('<QQ',d,off+8)
            name=d[off+32:d.find(b'\x00',off+32)].decode(errors='replace'); ents.append((name,vmaddr,fileoff))
        off+=cmdsize
    print('===',label,'fixups',fx,'entries',len(ents))
    if not fx: return
    fo,fs=fx
    fixups_version,starts_offset,imports_offset,symbols_offset,imports_count,imports_format,symbols_format=struct.unpack_from('<7I',d,fo)
    print(' hdr ver',fixups_version,'starts_off',hex(starts_offset),'imports',imports_count,'imports_fmt',imports_format)
    base=fo+starts_offset
    seg_count=struct.unpack_from('<I',d,base)[0]
    print(' seg_count',seg_count)
    seg_offsets=list(struct.unpack_from('<%dI'%seg_count,d,base+4))
    for i,so in enumerate(seg_offsets[:8]):
        if so==0:
            print('  seg',i,'offset 0'); continue
        si=base+so
        size,page_size,pointer_format,segment_offset,max_valid,page_count=struct.unpack_from('<IHHQIH',d,si)
        print('  seg',i,'size',hex(size),'page',hex(page_size),'pfmt',pointer_format,'segoff',hex(segment_offset),'pages',page_count)
        if i>6: break
    print(' total seg infos',len(seg_offsets))
for path,label,efo,eva in [('/mnt/g/ios26/boot26_kernel.macho','BUILT',0x580000,0xfffffff007584000),('/home/g12233/UniXNU-main/out/ipsw/23F84/kernelcache.decompressed','APPLE',0x8000,0xfffffe000b484000)]:
    analyze(path,label,efo,eva,None)