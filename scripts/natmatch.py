import struct
REF='/home/g12233/UniXNU-main/out/ipsw/23F84/kernelcache.decompressed'
N='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/mach.development.bcm2837.unstripped.noctf'
ref=open(REF,'rb').read(); nat=open(N,'rb').read()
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
rsegs,rents,_=parse(ref,0)
kseg=None
for e,fo2 in rents:
    if e=='com.apple.kernel':
        kseg,_,_=parse(ref,fo2); break
def va2fo(va):
    for name,sva,vs,fo,fs in kseg:
        if sva<=va<sva+vs: return fo+(va-sva)
    return None
nsegs,_,nsym=parse(nat,0)
symoff,nsyms,stroff,strsize=nsym
names=[]
for i in range(nsyms):
    at=symoff+i*16
    n_strx,ntype,nsect,ndesc,n_value=struct.unpack_from('<IBBHQ',nat,at)
    end=nat.find(b'\x00',stroff+n_strx)
    s=nat[stroff+n_strx:end].decode(errors='replace')
    if n_value: names.append((n_value,s))
names.sort()
addrs=[a for a,_ in names]
import bisect
tgts=[0xa76c000,0xa7b50f8,0xa7f3364,0xa938124,0xa96a0c4,0xacf9870,0xae96de0,0xb007294]
for t in tgts:
    fo=va2fo(t)
    if fo is None: print(hex(t),'no fo'); continue
    pat=ref[fo:fo+64]
    found=None
    for name,va,vs,o,fs in nsegs:
        if not fs: continue
        blob=nat[o:o+fs]
        idx=blob.find(pat)
        if idx>=0:
            hitva=va+idx
            i=bisect.bisect_right(addrs,hitva)-1
            found=(name,hex(hitva),names[i][1] if i>=0 else '?',hex(hitva-names[i][0]) if i>=0 else '')
            break
    print(hex(t),'match',found)