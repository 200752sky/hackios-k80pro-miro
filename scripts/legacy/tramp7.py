import struct
src='/mnt/g/ios26/kernel_tramp6.macho'
dst='/mnt/g/ios26/kernel_tramp7.macho'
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
segs,ents=parse(d,0)
NOP=0xD503201F
PAC2={0xDAC10000:0,0xDAC10400:0,0xDAC10800:0,0xDAC10C00:0,0xDAC11000:0,0xDAC11400:0,0xDAC11800:0,0xDAC11C00:0,
      0xDAC12000:0,0xDAC12400:0,0xDAC12800:0,0xDAC12C00:0,0xDAC13000:0,0xDAC13400:0,0xDAC13800:0,0xDAC13C00:0}
def ldra_to_ldr(w):
    rt=w&0x1F; rn=(w>>5)&0x1F
    imm9=(w>>12)&0x1FF
    if imm9 & 0x100: imm9-=0x200
    imm=imm9*8
    mode=(w>>10)&3
    if mode!=1: return None,None
    if imm>=0 and imm%8==0:
        return 0xF9400000 | ((imm//8 & 0xFFF)<<10) | (rn<<5) | rt, 1
    else:
        return 0xF8400000 | ((imm & 0x1FF)<<12) | (rn<<5) | rt, 1
pac_n=0; ldra_n=0; ldra_modes={1:0,3:0,0:0,2:0}
for vm,f in ents:
    s2,_=parse(d,f)
    for va,vs,segfo,fs,prot in s2:
        if not (prot&4) or fs==0: continue
        for off in range(segfo, segfo+fs-3, 4):
            w=struct.unpack_from('<I',d,off)[0]
            if (w & 0xFFFFFC00) in PAC2:
                struct.pack_into('<I',d,off,NOP); pac_n+=1; continue
            if (w & 0xFF200000) == 0xF8200000:
                mode=(w>>10)&3; ldra_modes[mode]=ldra_modes.get(mode,0)+1
                nw,ok=ldra_to_ldr(w)
                if ok:
                    struct.pack_into('<I',d,off,nw); ldra_n+=1
print('pac noped',pac_n,'ldra converted',ldra_n,'modes',ldra_modes)
open(dst,'wb').write(bytes(d))
print('wrote',dst)