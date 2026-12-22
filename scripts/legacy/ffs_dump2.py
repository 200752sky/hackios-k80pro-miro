import struct, uuid, os

XREF='/home/g12233/mu-silicium-miro/Build/miroPkg/RELEASE_CLANGPDB/FV/Guid.xref'
names={}
for line in open(XREF, errors='replace'):
    p=line.split()
    if len(p)>=2: names[p[0].lower()]=p[1]

def parse(path,label):
    d=open(path,'rb').read()
    base=d.find(b'_FVH')-0x28
    fv_len=struct.unpack_from('<Q',d,base+0x20)[0]
    hdr_len=struct.unpack_from('<H',d,base+0x30)[0]
    ext=struct.unpack_from('<H',d,base+0x34)[0]
    if ext:
        esz=struct.unpack_from('<I',d,base+ext+16)[0]
        start=base+((ext+esz+7)//8*8)
    else:
        start=base+((hdr_len+7)//8*8)
    print(f'{label}: fv@{base:#x} len {fv_len:#x} start {start:#x}')
    off=start; files=[]
    while off+24 <= base+fv_len:
        g=d[off:off+16]
        if g==b'\xff'*16: break
        t=d[off+18]; sz=d[off+20]|(d[off+21]<<8)|(d[off+22]<<16)
        if sz==0: break
        files.append((str(uuid.UUID(bytes_le=g)).upper(),t,sz,off))
        off+=(sz+7)//8*8
    print(f'{label}: {len(files)} ffs files, last end {off-base:#x}')
    return files

gf=parse('/tmp/good_fvmain.bin','GOOD(auto24)')
cf=parse('/tmp/cur_fvmain.bin','CUR(13:48)')
gs={x[0]:x for x in gf}; cs={x[0]:x for x in cf}
print('\n=== ONLY IN GOOD (auto24 boots) ===')
for g in sorted(set(gs)-set(cs)): print('  -',names.get(g.lower(),'?'),g,hex(gs[g][2]))
print('\n=== ONLY IN CUR (13:48 blackscreen) ===')
for g in sorted(set(cs)-set(gs)): print('  +',names.get(g.lower(),'?'),g,hex(cs[g][2]))
print('\n=== SIZE CHANGES ===')
for g in sorted(set(gs)&set(cs)):
    if gs[g][2]!=cs[g][2]: print('  ~',names.get(g.lower(),'?'),hex(gs[g][2]),'->',hex(cs[g][2]))
