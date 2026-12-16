import struct
N='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/mach.development.bcm2837.unstripped.noctf'
d=open(N,'rb').read()
magic,_,_,ft,nc,_,_=struct.unpack_from('<IIIIIII',d,0)
off=32;symtab=None;segs=[]
for i in range(nc):
    cmd,cmdsize=struct.unpack_from('<II',d,off)
    if cmd==0x2: symtab=struct.unpack_from('<IIII',d,off+8)
    elif cmd==0x19:
        va,vs,fo,fs=struct.unpack_from('<QQQQ',d,off+24); segs.append((va,vs,fo,fs))
    off+=cmdsize
symoff,nsyms,stroff,strsize=symtab
names={}
for i in range(nsyms):
    at=symoff+i*16
    n_strx,ntype,nsect,ndesc,n_value=struct.unpack_from('<IBBHQ',d,at)
    if n_strx>=strsize or not n_value: continue
    end=d.find(b'\x00',stroff+n_strx)
    names[d[stroff+n_strx:end].decode(errors='replace')]=n_value
bsd=names['_bsd_init']; tgt=names['_native_source_storage_start']
# find containing segment
def seg_of(va):
    for sva,vs,fo,fs in segs:
        if sva<=va<sva+vs: return sva,vs,fo,fs
    return None
sva,vs,fo,fs=seg_of(bsd)
start=fo+(bsd-sva)
print('bsd_init seg',hex(sva),hex(vs),'tgt',hex(tgt))
hits=[]
for k in range(0,0x4000,4):
    w,=struct.unpack_from('<I',d,start+k)
    if (w>>26)&0x3f == 0x25:  # BL
        imm=w&0x3FFFFFF
        if imm & (1<<25): imm-=(1<<26)
        target=bsd+k+(imm<<2)
        if target==tgt: hits.append(k)
print('BL sites in bsd_init -> target:', hits, 'bsd len limit 0x4000')
# also check call in whole binary
allhits=[]
for sva2,vs2,fo2,fs2 in segs:
    if not fs2: continue
    for k in range(0,fs2-4,4):
        w,=struct.unpack_from('<I',d,fo2+k)
        if (w>>26)&0x3f==0x25:
            imm=w&0x3FFFFFF
            if imm & (1<<25): imm-=(1<<26)
            target=(sva2+k+(imm<<2))&0xffffffffffffffff
            if target==tgt: allhits.append(sva2+k)
print('all BL sites to native_source_storage_start:',[hex(h) for h in allhits][:10])