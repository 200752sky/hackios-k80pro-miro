import struct
src='/mnt/g/ios26/kernel_nopac.macho'
dst='/mnt/g/ios26/kernel_pacoff.macho'
d=bytearray(open(src,'rb').read())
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
PAC2_BASES={0xDAC10000,0xDAC10400,0xDAC10800,0xDAC10C00,0xDAC11000,0xDAC11400,0xDAC11800,0xDAC11C00}
PACZ_BASES={0xDAC12000,0xDAC12400,0xDAC12800,0xDAC12C00,0xDAC13000,0xDAC13400,0xDAC13800,0xDAC13C00}
NOP=0xD503201F
segs,ents=parse(d,0)
total=0
for vm,fo in ents:
    s2,_=parse(d,fo)
    for va,vs,segfo,fs,prot in s2:
        if not (prot & 4) or fs==0: continue
        n=0
        for off in range(segfo, segfo+fs-3, 4):
            w=struct.unpack_from('<I',d,off)[0]
            if (w & 0xFFE0FC00) in PAC2_BASES or (w & 0xFFFFFC00) in PACZ_BASES:
                struct.pack_into('<I',d,off,NOP); n+=1
        total+=n
print('pac instructions noped',total)
open(dst,'wb').write(bytes(d))
print('wrote',dst)