import struct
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
allsegs=list(segs)
for vm,f in ents:
    s2,_=parse(d,f)
    allsegs+=s2
target=0x52802C88  # mov w8,#0x164 = 356
hits=[]
for nm,va,vs,fo,fs,prot in allsegs:
    if not (prot&4) or fs==0: continue
    for o in range(fo, fo+fs-3, 4):
        w=struct.unpack_from('<I',d,o)[0]
        if w==target:
            hits.append(va+(o-fo))
print('mov w8,#356 hits',len(hits),[hex(h) for h in hits[:20]])
for h in hits[:10]:
    for nm,va,vs,fo,fs,prot in allsegs:
        if va<=h<va+vs:
            o=fo+(h-va)
            print('==',hex(h),'seg',nm)
            print(d[o-32:o+48].hex())
            break