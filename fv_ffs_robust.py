import struct, uuid, os

XREF='/home/g12233/mu-silicium-miro/Build/miroPkg/RELEASE_CLANGPDB/FV/Guid.xref'
names={}
for line in open(XREF, errors='replace'):
    p=line.split()
    if len(p)>=2: names[p[0].lower()]=p[1]

d=open('/mnt/g/ios26/work/good_fvmain.bin','rb').read()
base=d.find(b'_FVH')-0x28
fv_len=struct.unpack_from('<Q',d,base+0x20)[0]
ext=struct.unpack_from('<H',d,base+0x34)[0]
esz=struct.unpack_from('<I',d,base+ext+16)[0]
start=base+((ext+esz+7)//8*8)
end=base+fv_len

def valid(off):
    if off+24>end: return False
    t=d[off+18]
    if not (1<=t<=0x0f): return False
    sz=d[off+20]|(d[off+21]<<8)|(d[off+22]<<16)
    if sz<24 or off+sz>end: return False
    # first section sanity
    ssz=d[off+24]|(d[off+25]<<8)|(d[off+26]<<16)
    if ssz<4 or ssz>sz-24:
        # allow zero-section files (e.g. padding) only rarely
        return False
    return True

off=start; files=[]; resyncs=0
while off<end:
    if valid(off):
        t=d[off+18]; sz=d[off+20]|(d[off+21]<<8)|(d[off+22]<<16)
        g=str(uuid.UUID(bytes_le=d[off:off+16])).upper()
        files.append((g,t,sz,off))
        off=(off+sz+7)//8*8
    else:
        off+=8; resyncs+=1
print('GOOD files found', len(files), 'resync steps', resyncs)
hit=[f for f in files if d[f[3]:f[3]+f[2]].find(b'unixnu.toml')>=0]
print('files containing unixnu.toml:', [(names.get(h[0].lower(),'?'),h[0],hex(h[2])) for h in hit])
print('\nfirst 12 GOOD files:')
for g,t,sz,o in files[:12]:
    print(f'  {names.get(g.lower(),"?"):28s} {g} type {t:#x} size {sz:#x} @{o-base:#x}')
tot=sum(f[2] for f in files)
print('\ntotal payload in files', hex(tot), 'fv len', hex(fv_len))
