import struct
src='/mnt/g/ios26/kernel_tramp7.macho'
dst='/mnt/g/ios26/kernel_tramp10.macho'
d=bytearray(open(src,'rb').read())
def parse(d, base):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', d, base)
    off=base+32; segs=[]; ents=[]
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II', d, off)
        if cmd==0x19:
            name=d[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
            va,vs,fo,fs=struct.unpack_from('<QQQQ', d, off+24); prot=struct.unpack_from('<I',d,off+60)[0]
            segs.append((name,va,vs,fo,fs,prot))
        elif cmd==0x80000035:
            vmaddr,fileoff=struct.unpack_from('<QQ', d, off+8); ents.append((vmaddr,fileoff))
        off+=cmdsize
    return segs,ents
segs,ents=parse(d,0)
kern_entry=[e for e in ents if e[0]==0xfffffff007584000][0]
ksegs,_=parse(d,kern_entry[1])
# cave: find zero run in __TEXT_EXEC
cave=None
for name,va,vs,fo,fs,prot in ksegs:
    if name!='__TEXT_EXEC' or fs==0: continue
    blob=d[fo:fo+fs]
    # append at end of trampoline area: find first 32-byte zero run after 0x100 bytes of previous tramp region
    for i in range(0x200, fs-32, 8):
        if all(b==0 for b in blob[i:i+16]):
            cave=(va+i, fo+i); break
    if cave: break
print('cave',[hex(x) for x in cave])
cave_va,cave_fo=cave
struct.pack_into('<I',d,cave_fo,0x52800000)
struct.pack_into('<I',d,cave_fo+4,0xD65F03C0)
target=0xfffffff00b093ff0
patched=0
for vm,f in ents:
    s2,_=parse(d,f)
    for name,va,vs,segfo,fs,prot in s2:
        if not (prot&4) or fs==0: continue
        for off in range(segfo, segfo+fs-3, 4):
            w=struct.unpack_from('<I',d,off)[0]
            if (w & 0xFC000000)!=0x94000000: continue
            imm=w&0x3FFFFFF
            if imm & (1<<25): imm-=(1<<26)
            pc=va+(off-segfo)
            if ((pc+(imm<<2))&0xFFFFFFFFFFFFFFFF)!=target: continue
            newimm=((cave_va-pc)>>2)&0x3FFFFFF
            struct.pack_into('<I',d,off,0x94000000|newimm); patched+=1
print('trap calls redirected',patched)
open(dst,'wb').write(bytes(d))
print('wrote',dst)