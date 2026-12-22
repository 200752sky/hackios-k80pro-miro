import struct, bisect
d=open('/mnt/g/ios26/boot26_kernel.macho','rb').read()
def parse(d, base):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', d, base)
    off=base+32; segs=[]; ents=[]
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II', d, off)
        if cmd==0x19:
            name=d[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
            va,vs,fo,fs=struct.unpack_from('<QQQQ', d, off+24)
            prot=struct.unpack_from('<I',d,off+60)[0]
            segs.append((name,va,vs,fo,fs,prot))
        elif cmd==0x80000035:
            vmaddr,fileoff=struct.unpack_from('<QQ', d, off+8)
            ents.append((vmaddr,fileoff))
        off+=cmdsize
    return segs,ents
segs,ents=parse(d,0)
kern_entry=[e for e in ents if e[0]==0xfffffff007584000][0]
ksegs,_=parse(d,kern_entry[1])
def va2fo(va):
    for name,sva,vs,segfo,fs,prot in ksegs:
        if sva<=va<sva+vs: return segfo+(va-sva)
    return None
syms=[]
for line in open('/mnt/g/ios26/knm.txt'):
    p=line.split()
    if len(p)<3: continue
    a=p[0]
    if not a.startswith('fffffff0'): continue
    try: v=int(a,16)
    except: continue
    syms.append((v,line.rstrip()))
syms.sort()
addrs=[s[0] for s in syms]
def name_of(t):
    i=bisect.bisect_right(addrs,t)-1
    if i<0: return '?'
    return syms[i][1]+' +'+hex(t-syms[i][0])
start=0xfffffff00b06dd60; end=0xfffffff00b06eaa4
fo=va2fo(start)
n=(end-start)//4
for i in range(n):
    w=struct.unpack_from('<I',d,fo+i*4)[0]
    pc=start+i*4
    if (w & 0xFC000000)==0x94000000:
        imm=w&0x3FFFFFF
        if imm & (1<<25): imm-=(1<<26)
        tgt=(pc+(imm<<2))&0xFFFFFFFFFFFFFFFF
        nm=name_of(tgt)
        if any(k in nm for k in ('fips','panic','post','ccpost','crypto_post')):
            print(hex(pc),'bl',hex(tgt),nm)
print('total instr words',n)