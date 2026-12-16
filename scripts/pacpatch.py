import struct
src='/mnt/g/ios26/boot26_kernel.macho'
dst='/mnt/g/ios26/kernel_pacpatch.macho'
d=bytearray(open(src,'rb').read())

def patches_word(w):
    if (w & 0xFFFFFC1F) == 0xD61F081F:   # BRAAZ
        return 0xD61F0000 | (w & 0x3E0)
    if (w & 0xFFFFFC1F) == 0xD61F0C1F:   # BRABZ
        return 0xD61F0000 | (w & 0x3E0)
    if (w & 0xFFFFFC1F) == 0xD63F081F:   # BLRAAZ
        return 0xD63F0000 | (w & 0x3E0)
    if (w & 0xFFFFFC1F) == 0xD63F0C1F:   # BLRABZ
        return 0xD63F0000 | (w & 0x3E0)
    if (w & 0xFFE0FC00) == 0xD71F0800:   # BRAA
        return 0xD61F0000 | (w & 0x3E0)
    if (w & 0xFFE0FC00) == 0xD71F0C00:   # BRAB
        return 0xD61F0000 | (w & 0x3E0)
    if (w & 0xFFE0FC00) == 0xD73F0800:   # BLRAA
        return 0xD63F0000 | (w & 0x3E0)
    if (w & 0xFFE0FC00) == 0xD73F0C00:   # BLRAB
        return 0xD63F0000 | (w & 0x3E0)
    return None

def parse(d, base):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', d, base)
    off=base+32; segs=[]; ents=[]
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II', d, off)
        if cmd==0x19:
            va,vs,fo,fs=struct.unpack_from('<QQQQ', d, off+24)
            initprot=struct.unpack_from('<I', d, off+60)[0]
            segs.append((va,vs,fo,fs,initprot))
        elif cmd==0x80000035:
            vmaddr,fileoff=struct.unpack_from('<QQ', d, off+8)
            name=d[off+32:d.find(b'\x00',off+32)].decode(errors='replace')
            ents.append((name,vmaddr,fileoff))
        off+=cmdsize
    return segs,ents

segs,ents=parse(d,0)
total=0
regions=[]
for name,vm,fo in ents:
    s2,e2=parse(d,fo)
    for va,vs,segfo,fs,prot in s2:
        if (prot & 4) and fs and segfo+fs<=len(d):
            regions.append((name,va,segfo,fs))
for name,va,fo,fs in regions:
    n=0
    for off in range(fo, fo+fs-3, 4):
        w=struct.unpack_from('<I',d,off)[0]
        nw=patches_word(w)
        if nw is not None:
            struct.pack_into('<I',d,off,nw); n+=1
    if n: print(name,hex(va),'patched',n)
    total+=n
print('total patched',total)
open(dst,'wb').write(bytes(d))
print('wrote',dst)