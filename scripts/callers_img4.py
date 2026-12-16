import struct, bisect
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel/kernel.macho'
d=open(K,'rb').read()
def parse(dd, base):
    magic,_,_,ft,nc,_,_=struct.unpack_from('<IIIIIII',dd,base)
    off=base+32; segs=[]; ents=[]
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II',dd,off)
        if cmd==0x19:
            name=dd[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
            va,vs,fo,fs=struct.unpack_from('<QQQQ',dd,off+24); segs.append((name,va,vs,fo,fs))
        elif cmd==0x80000035:
            eid_off=struct.unpack_from('<I',dd,off+24)[0]
            eid=dd[off+eid_off:].split(b'\x00')[0].decode(errors='replace')
            ents.append((eid,struct.unpack_from('<Q',dd,off+16)[0]))
        off+=cmdsize
    return segs,ents
segs,ents=parse(d,0)
img4=None
for e,fo2 in ents:
    if e=='com.apple.security.AppleImage4':
        img4,_=parse(d,fo2)
print('image4 segs',[(n,hex(v),hex(s)) for n,v,s,f in img4][:4])
text=[(v,s,fo,f) for v,s,fo,f in img4 if n=='__TEXT_EXEC' for n in [0]][0] if False else None
for n,v,vs,fo,fs in img4:
    if n=='__TEXT_EXEC': text=(v,vs,fo,fs)
v0,vs0,fo0,fs0=text
low,high=v0,v0+vs0
native_final=[(v,s,fo,f) for n,v,s,fo,f in segs if n=='__TEXT_EXEC'][0]
nv,ns,nfo,nfs=native_final
# native link slide: new - 0xfffffff0072dc000
slide=nv-0xfffffff0072dc000
print('native __TEXT_EXEC final',hex(nv),'slide',hex(slide),'image4 range',hex(low),hex(high))
N='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/mach.development.bcm2837.unstripped.noctf'
nd=open(N,'rb').read()
magic,_,_,ft,nc,_,_=struct.unpack_from('<IIIIIII',nd,0)
off=32;symtab=None;nsegs=[]
for i in range(nc):
    cmd,cmdsize=struct.unpack_from('<II',nd,off)
    if cmd==0x2: symtab=struct.unpack_from('<IIII',nd,off+8)
    elif cmd==0x19:
        va,vs,fo,fs=struct.unpack_from('<QQQQ',nd,off+24); nsegs.append((va,vs,fo,fs))
    off+=cmdsize
symoff,nsyms,stroff,strsize=symtab
syms=[]
for i in range(nsyms):
    at=symoff+i*16
    n_strx,ntype,nsect,ndesc,n_value=struct.unpack_from('<IBBHQ',nd,at)
    if n_strx>=strsize or not n_value: continue
    end=nd.find(b'\x00',stroff+n_strx)
    syms.append((n_value,nd[stroff+n_strx:end].decode(errors='replace')))
syms.sort(); addrs=[a for a,_ in syms]
hits=[]
for fo in range(nfo, nfo+nfs-4, 4):
    w,=struct.unpack_from('<I',d,fo)
    if (w>>26)&0x3f in (0x25,): # BL
        imm=w&0x3FFFFFF
        if imm & (1<<25): imm-=(1<<26)
        pc=nv+(fo-nfo)
        tgt=(pc+(imm<<2))&0xFFFFFFFFFFFFFFFF
        if low<=tgt<high:
            nat=pc-slide
            i2=bisect.bisect_right(addrs,nat)-1
            hits.append((hex(pc),syms[i2][1] if i2>=0 else '?',hex(nat-syms[i2][0]) if i2>=0 else '',hex(tgt)))
print('BL into image4:',len(hits))
for h in hits[:20]: print(h)