import struct
src='/mnt/g/ios26/kernel_final.macho'
dst='/mnt/g/ios26/kernel_final2.macho'
d=bytearray(open(src,'rb').read())
BASES={0xD61F0800:0xD61F0000,0xD61F0C00:0xD61F0000,0xD63F0800:0xD63F0000,0xD63F0C00:0xD63F0000,
       0xD71F0800:0xD61F0000,0xD71F0C00:0xD61F0000,0xD73F0800:0xD63F0000,0xD73F0C00:0xD63F0000}
def parse(d, base):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', d, base)
    off=base+32; segs=[]; ents=[]
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II', d, off)
        if cmd==0x19:
            va,vs,fo,fs=struct.unpack_from('<QQQQ', d, off+24)
            prot=struct.unpack_from('<I', d, off+60)[0]
            segs.append((va,vs,fo,fs,prot))
        elif cmd==0x80000035:
            vmaddr,fileoff=struct.unpack_from('<QQ', d, off+8)
            ents.append((vmaddr,fileoff))
        off+=cmdsize
    return segs,ents
segs,ents=parse(d,0)
total=0
for vm,f in ents:
    s2,_=parse(d,f)
    for va,vs,segfo,fs,prot in s2:
        if not (prot & 4) or fs==0: continue
        n=0
        for off in range(segfo, segfo+fs-3, 4):
            w=struct.unpack_from('<I',d,off)[0]
            key=w & 0xFFFFFC00
            if key in BASES:
                rn=(w>>5)&31
                word=BASES[key] | (rn<<5)
                struct.pack_into('<I',d,off,word); n+=1
        total+=n
print('remaining PAC branches patched',total)
open(dst,'wb').write(bytes(d))
print('wrote',dst)