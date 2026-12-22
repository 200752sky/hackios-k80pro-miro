import struct
src='/mnt/g/ios26/boot26_kernel.macho'
dst='/mnt/g/ios26/kernel_nopac.macho'
d=bytearray(open(src,'rb').read())
def patches_word(w):
    if (w & 0xFFFFFC1F) == 0xD61F081F: return 0xD61F0000 | (w & 0x3E0)
    if (w & 0xFFFFFC1F) == 0xD61F0C1F: return 0xD61F0000 | (w & 0x3E0)
    if (w & 0xFFFFFC1F) == 0xD63F081F: return 0xD63F0000 | (w & 0x3E0)
    if (w & 0xFFFFFC1F) == 0xD63F0C1F: return 0xD63F0000 | (w & 0x3E0)
    if (w & 0xFFE0FC00) == 0xD71F0800: return 0xD61F0000 | (w & 0x3E0)
    if (w & 0xFFE0FC00) == 0xD71F0C00: return 0xD61F0000 | (w & 0x3E0)
    if (w & 0xFFE0FC00) == 0xD73F0800: return 0xD63F0000 | (w & 0x3E0)
    if (w & 0xFFE0FC00) == 0xD73F0C00: return 0xD63F0000 | (w & 0x3E0)
    return None
def parse(d, base):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', d, base)
    off=base+32; segs=[]; ents=[]; fix=None
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II', d, off)
        if cmd==0x19:
            va,vs,fo,fs=struct.unpack_from('<QQQQ', d, off+24)
            prot=struct.unpack_from('<I', d, off+60)[0]
            segs.append((va,vs,fo,fs,prot))
        elif cmd==0x80000034:
            fix=struct.unpack_from('<II', d, off+8)
        elif cmd==0x80000035:
            vmaddr,fileoff=struct.unpack_from('<QQ', d, off+8)
            ents.append((vmaddr,fileoff))
        off+=cmdsize
    return segs,ents,fix
segs,ents,fix=parse(d,0)
total_branch=0
for vm,fo in ents:
    s2,_,_=parse(d,fo)
    for va,vs,segfo,fs,prot in s2:
        if not (prot & 4) or not fs: continue
        n=0
        for off in range(segfo, segfo+fs-3, 4):
            w=struct.unpack_from('<I',d,off)[0]
            nw=patches_word(w)
            if nw is not None:
                struct.pack_into('<I',d,off,nw); n+=1
        total_branch+=n
print('branch instructions patched', total_branch)
# clear auth bit on all fixup chain entries
fo=fix[0]
starts_offset=struct.unpack_from('<I',d,fo+4)[0]
base=fo+starts_offset
seg_count=struct.unpack_from('<I',d,base)[0]
seg_offsets=list(struct.unpack_from('<%dI'%seg_count,d,base+4))
total_auth=0
for so in seg_offsets:
    if so==0: continue
    si=base+so
    size,page_size,pfmt,segoff,max_valid,page_count=struct.unpack_from('<IHHQIH',d,si)
    starts=list(struct.unpack_from('<%dH'%page_count,d,si+22))
    for pg in range(page_count):
        st=starts[pg]
        if st==0xFFFF or (st & 0x8000): continue
        off=st
        while True:
            fa=segoff+pg*page_size+off
            v=struct.unpack_from('<Q',d,fa)[0]
            if v & (1<<63):
                struct.pack_into('<Q',d,fa,v & ~(1<<63)); total_auth+=1
            nxt=(v>>51)&0xFFF
            if nxt==0: break
            off+=nxt*4
            if off>=page_size: break
print('auth fixup words cleared', total_auth)
open(dst,'wb').write(bytes(d))
print('wrote',dst)