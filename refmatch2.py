import struct, bisect
REF='/home/g12233/UniXNU-main/out/ipsw/23F84/kernelcache.decompressed'
REFB='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/build/xnu/fileset-reference/mach.release.bcm2837.unstripped.noctf'
ref=open(REF,'rb').read(); rb=open(REFB,'rb').read()
def parse(dd, base):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', dd, base)
    off=base+32; segs=[]; ents=[]; symtab=None
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II', dd, off)
        if cmd==0x19:
            name=dd[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
            va,vs,fo,fs=struct.unpack_from('<QQQQ', dd, off+24); segs.append((name,va,vs,fo,fs))
        elif cmd==0x80000035:
            eid_off=struct.unpack_from('<I',dd,off+24)[0]
            eid=dd[off+eid_off:].split(b'\x00')[0].decode(errors='replace')
            ents.append((eid,struct.unpack_from('<Q',dd,off+16)[0]))
        elif cmd==0x2: symtab=struct.unpack_from('<IIII',dd,off+8)
        off+=cmdsize
    return segs,ents,symtab
_,rents,_=parse(ref,0)
rsegs=[]
for e,fo2 in rents:
    s2,_,_=parse(ref,fo2)
    for name,va,vs,fo,fs in s2: rsegs.append((e,name,va,vs,fo,fs))
rsegs.sort(key=lambda x:x[2])
def locate(va):
    for e,name,sva,vs,fo,fs in rsegs:
        if sva<=va<sva+vs: return e,name,fo+(va-sva)
    return None
bs,_,bsym=parse(rb,0)
symoff,nsyms,stroff,strsize=bsym
bnames=[]
for i in range(nsyms):
    at=symoff+i*16
    n_strx,ntype,nsect,ndesc,n_value=struct.unpack_from('<IBBHQ',rb,at)
    end=rb.find(b'\x00',stroff+n_strx)
    s=rb[stroff+n_strx:end].decode(errors='replace')
    if n_value: bnames.append((n_value,s))
bnames.sort(); baddrs=[a for a,_ in bnames]
tgts=[0xa76c000,0xa7b50f8,0xa7f3364,0xa938124,0xa96a0c4,0xacf9870,0xae96de0,0xb007294]
for t in tgts:
    loc=locate(0xfffffe0000000000|t) if t<0x100000000 else locate(t)
    if loc is None: print(hex(t),'no loc'); continue
    e,name,fo=loc
    pat=ref[fo:fo+64]
    hit=None
    for sn,sva,vs,sfo,sfs in bs:
        if not sfs or sn not in ('__TEXT','__TEXT_EXEC','__PRELINK_TEXT'): continue
        idx=rb.find(pat,sfo,sfo+sfs)
        if idx>=0:
            hva=sva+(idx-sfo)
            i=bisect.bisect_right(baddrs,hva)-1
            hit=(sn,hex(hva),bnames[i][1],hex(hva-bnames[i][0]))
            break
    print(hex(t),'in',e,name,'match',hit)