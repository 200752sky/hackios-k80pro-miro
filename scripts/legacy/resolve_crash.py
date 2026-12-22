import json, struct, bisect
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel'
k=open(K+'/kernel.macho','rb').read()
rep=json.load(open(K+'/kernel.json'))
def parse(dd, base):
    magic,_,_,ft,nc,_,_=struct.unpack_from('<IIIIIII',dd,base)
    off=base+32; segs=[]
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II',dd,off)
        if cmd==0x19:
            name=dd[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
            va,vs,fo,fs=struct.unpack_from('<QQQQ',dd,off+24); segs.append((name,va,vs,fo,fs))
        off+=cmdsize
    return segs
segs=parse(k,0)
pc=0xfffffff008d488e0
for name,va,vs,fo,fs in segs:
    if va<=pc<va+vs: print('output seg',name,hex(va),hex(vs))
N='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/mach.development.bcm2837.unstripped.noctf'
d=open(N,'rb').read()
magic,_,_,ft,nc,_,_=struct.unpack_from('<IIIIIII',d,0)
off=32;symtab=None;nsegs=[]
for i in range(nc):
    cmd,cmdsize=struct.unpack_from('<II',d,off)
    if cmd==0x2: symtab=struct.unpack_from('<IIII',d,off+8)
    elif cmd==0x19:
        va,vs,fo,fs=struct.unpack_from('<QQQQ',d,off+24); nsegs.append((va,vs,fo,fs))
    off+=cmdsize
symoff,nsyms,stroff,strsize=symtab
syms=[]
for i in range(nsyms):
    at=symoff+i*16
    n_strx,ntype,nsect,ndesc,n_value=struct.unpack_from('<IBBHQ',d,at)
    if n_strx>=strsize or not n_value: continue
    end=d.find(b'\x00',stroff+n_strx)
    syms.append((n_value,d[stroff+n_strx:end].decode(errors='replace')))
syms.sort(); addrs=[a for a,_ in syms]
# find slide for the native segment in output layout: use kernel.json statistics segment_layout for __TEXT and __TEXT_EXEC
lay=rep['statistics']['segment_layout']
print('layout keys', list(lay.keys())[:10])
for seg_name in ('__TEXT','__TEXT_EXEC'):
    if seg_name in lay: print(seg_name, lay[seg_name])
# native link va of segment containing native pc: find nseg whose old/new layout maps
for va,vs,fo,fs in nsegs:
    pass