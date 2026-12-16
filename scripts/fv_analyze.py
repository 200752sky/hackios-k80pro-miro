#!/usr/bin/env python3
import struct, os
FD='/mnt/g/ios26/boot26_fd.bin'
fd=open(FD,'rb').read()
sig=fd[:8]
print('sig', sig, 'size', len(fd))
fvlen=struct.unpack_from('<Q', fd, 32)[0]
hdrlen=struct.unpack_from('<H', fd, 48)[0]
print('FvLength', hex(fvlen), 'hdrlen', hex(hdrlen), 'attrs', hex(struct.unpack_from('<I', fd, 16)[0]))
off=hdrlen
files=[]
free_start=None
while off+24 <= fvlen:
    guid=fd[off:off+16]
    ic=struct.unpack_from('<H', fd, off+16)[0]
    ftype=fd[off+18]; attr=fd[off+19]
    size=struct.unpack_from('<I', fd, off+20)[0] & 0xFFFFFF
    state=fd[off+23]
    if ftype==0xFF or size==0:
        free_start=off; break
    files.append((off, guid, ftype, attr, size, state))
    off += (size + 7) & ~7
print('files', len(files), 'free_start', hex(free_start) if free_start else None, 'free bytes', fvlen-free_start if free_start else 0)
# parse sections of each file: count types
from collections import Counter
ctr=Counter(); pe_sizes={}
for off,guid,ftype,attr,size,state in files:
    p=off+24; end=off+size
    while p+4<=end:
        ssize=struct.unpack_from('<I', fd, p)[0] & 0xFFFFFF
        stype=fd[p+3]
        if ssize<4 or p+ssize>end: break
        ctr[stype]+=1
        if stype==0x10:
            pe_sizes[off]=ssize-4
        p+= (ssize+3)&~3
print('section types', dict(ctr))
# miro set
miro={}
MD='/mnt/g/ios26/device/miro_uefi_drivers'
for f in os.listdir(MD):
    if f.endswith('.efi'):
        g=f[:-4].split('__')[-1].upper()
        miro[g]=len(open(MD+'/'+f,'rb').read())
def gs(g):
    b=g
    return (f'{int.from_bytes(b[0:4],"little"):08X}-{int.from_bytes(b[4:6],"little"):04X}-{int.from_bytes(b[6:8],"little"):04X}-' + b[8:10].hex().upper() + '-' + b[10:16].hex().upper())
match=0; fits=0; bigger=[]
for off,guid,ftype,attr,size,state in files:
    g=gs(guid)
    if g in miro:
        match+=1
        orig=pe_sizes.get(off)
        if orig and miro[g] <= orig: fits+=1
        else: bigger.append((g, orig, miro[g]))
print('matched miro guids', match, 'fit-in-place', fits, 'bigger', len(bigger))
for b in bigger[:15]: print('  bigger:', b)