import struct
def analyze(path,label):
    d=open(path,'rb').read()
    nc=struct.unpack_from('<I',d,16)[0]; off=32; fx=None
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II',d,off)
        if cmd==0x80000034:
            fx=struct.unpack_from('<II',d,off+8)
        off+=cmdsize
    fo,fs=fx
    starts_offset=struct.unpack_from('<I',d,fo+4)[0]
    base=fo+starts_offset
    seg_count=struct.unpack_from('<I',d,base)[0]
    seg_offsets=list(struct.unpack_from('<%dI'%seg_count,d,base+4))
    print('===',label,'seg_count',seg_count)
    for i,so in enumerate(seg_offsets):
        if so==0:
            print(' seg',i,'none'); continue
        si=base+so
        size,page_size,pfmt,segoff,max_valid,page_count=struct.unpack_from('<IHHQIH',d,si)
        starts=list(struct.unpack_from('<%dH'%page_count,d,si+22))
        nonzero=[(j,hex(v)) for j,v in enumerate(starts) if v!=0xFFFF][:5]
        print(' seg',i,'pfmt',pfmt,'segoff',hex(segoff),'pages',page_count,'first_starts',nonzero)
        # examine page containing static_ifinit for BOOTDATA segoff 0x545c000
        if segoff==0x545c000:
            target_page=(0x5517a90-0x545c000)//page_size
            print('   BOOTDATA static_ifinit page',target_page,'start',hex(starts[target_page]) if target_page<len(starts) else 'OOB')
for p,l in [('/mnt/g/ios26/boot26_kernel.macho','BUILT'),('/home/g12233/UniXNU-main/out/ipsw/23F84/kernelcache.decompressed','APPLE')]:
    analyze(p,l)