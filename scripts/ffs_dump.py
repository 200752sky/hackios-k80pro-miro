import struct, uuid, os, sys

XREF='/home/g12233/mu-silicium-miro/Build/miroPkg/RELEASE_CLANGPDB/FV/Guid.xref'
names={}
for line in open(XREF, errors='replace'):
    p=line.split()
    if len(p)>=2: names[p[0].lower()]=p[1]

def parse(path, label):
    d=open(path,'rb').read()
    i=d.find(b'_FVH')
    base=i-0x28
    fv_len=struct.unpack_from('<Q',d,base+0x20)[0]
    hdr_len=struct.unpack_from('<H',d,base+0x30)[0]
    ext=struct.unpack_from('<H',d,base+0x34)[0]
    print(f'{label}: fv at {base:#x} len {fv_len:#x} hdr {hdr_len:#x} ext {ext:#x} file {len(d):#x}')
    off=base+hdr_len
    files=[]
    while off+24 <= base+fv_len:
        g=d[off:off+16]
        if g==b'\xff'*16: break
        t=d[off+18]
        sz=d[off+20]|(d[off+21]<<8)|(d[off+22]<<16)
        if sz==0: break
        gu=str(uuid.UUID(bytes_le=g)).upper()
        files.append((gu,t,sz,off))
        off += (sz+7)//8*8
    print(f'{label}: {len(files)} ffs files')
    return files

gf=parse('/tmp/good_fvmain.bin','GOOD(auto24)')
cf=parse('/tmp/cur_fvmain.bin','CUR(blackscreen)')
gs={x[0]:x for x in gf}; cs={x[0]:x for x in cf}
print('\n=== only in GOOD (auto24 boots) ===')
for g in sorted(set(gs)-set(cs)): print('  -',g,names.get(g.lower(),'?'),hex(gs[g][2]))
print('\n=== only in CUR (blackscreen) ===')
for g in sorted(set(cs)-set(gs)): print('  +',g,names.get(g.lower(),'?'),hex(cs[g][2]))
print('\n=== size/order changes ===')
for g in sorted(set(gs)&set(cs)):
    if gs[g][2]!=cs[g][2]:
        print('  ~',g,names.get(g.lower(),'?'),hex(gs[g][2]),'->',hex(cs[g][2]))
# order compare
go=[x[0] for x in gf]; co=[x[0] for x in cf]
if go!=co:
    print('\norder differs; first divergence:')
    for idx,(a,b) in enumerate(zip(go,co)):
        if a!=b:
            print('  idx',idx,'good',names.get(a.lower(),a),'cur',names.get(b.lower(),b)); break
