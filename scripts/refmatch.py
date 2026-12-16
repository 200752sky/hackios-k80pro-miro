import struct, bisect
REF='/home/g12233/UniXNU-main/out/ipsw/23F84/kernelcache.decompressed'
REFB='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/build/xnu/fileset-reference/mach.release.bcm2837.unstripped.noctf'
ref=open(REF,'rb').read()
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
segs,ents,_=parse(ref,0)
kseg=None
for e,fo2 in ents:
    if e=='com.apple.kernel':
        s2,_,_=parse(ref,fo2); kseg=s2; break
def va2fo(va):
    for name,sva,vs,fo,fs in kseg:
        if sva<=va<sva+vs: return fo+(va-sva)
    return None
rb=open(REFB,'rb').read()
bs,_,bsym=parse(rb,0)
print('refbuild symtab',bsym)
symoff,nsyms,stroff,strsize=bsym
names=[]
for i in range(nsyms):
    at=symoff+i*16
    n_strx,ntype,nsect,ndesc,n_value=struct.unpack_from('<IBBHQ',rb,at)
    end=rb.find(b'\x00',stroff+n_strx)
    s=rb[stroff+n_strx:end].decode(errors='replace')
    if n_value: names.append((n_value,s))
names.sort()
addrs=[a for a,_ in names]
tgts=[0xa76c000,0xa7b50f8,0xa7f3364,0xa938124,0xa96a0c4,0xacf9870,0xae96de0,0xb007294]
text=b''.join(rb[fo:fo+fs] for name,va,vs,fo,fs in bs if fs and name in ('__TEXT','__TEXT_EXEC','__PRELINK_TEXT'))
# map text concat offsets to va is complex; instead search each segment separately
for t in tgts:
    fo=va2fo(t)
    pat=ref[fo:fo+96]
    hits=[]
    for name,va,vs,o,fs in bs:
        if not fs or name not in ('__TEXT','__TEXT_EXEC','__PRELINK_TEXT'): continue
        blob=rb[o:o+fs]
        idx=blob.find(pat[:64])
        while idx>=0:
            hits.append((name,va+idx)); break
    print(hex(t),'hits',[(n,hex(a)) for n,a in hits][:3])