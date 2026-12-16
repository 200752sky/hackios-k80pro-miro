import struct
src='/mnt/g/ios26/boot26_ourkernel.macho'
dst='/mnt/g/ios26/kernel_our_tramp.macho'
d=bytearray(open(src,'rb').read())
def parse(d, base):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', d, base)
    off=base+32; segs=[]; ents=[]
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II', d, off)
        if cmd==0x19:
            name=d[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
            va,vs,fo,fs=struct.unpack_from('<QQQQ', d, off+24)
            prot=struct.unpack_from('<I', d, off+60)[0]
            segs.append((name,va,vs,fo,fs,prot))
        elif cmd==0x80000035:
            vmaddr,fileoff=struct.unpack_from('<QQ', d, off+8)
            ents.append((vmaddr,fileoff))
        off+=cmdsize
    return segs,ents
segs,ents=parse(d,0)
kernel_entry=[e for e in ents if e[0]==0xfffffff007584000][0]
ksegs,_=parse(d,kernel_entry[1])
cave=None
pref=[s for s in ksegs if s[0]=='__TEXT']+[s for s in ksegs if s[0]!='__TEXT']
for name,va,vs,segfo,fs,prot in pref:
    if not (prot & 4) or fs<0x400: continue
    blob=bytes(d[segfo:segfo+fs])
    need=0x300; run=0; start=0; found=None
    for i,b in enumerate(blob):
        if b==0:
            if run==0: start=i
            run+=1
            if run>=need: found=start; break
        else: run=0
    if found is not None:
        off=(found+15)&~15
        if off+need<=fs:
            cave=(va+off, segfo+off, name); print('cave',name,hex(va+off)); break
if cave is None: raise SystemExit('no cave')
cave_va,cave_fo,_=cave
MOV16=lambda n: 0xAA0003E0 | (n<<16) | 16
XPACI=lambda n: 0xDAC143E0 | n
BR=lambda n: 0xD61F0000 | (n<<5)
tb=bytearray(); offs={}
for n in range(31):
    offs[n]=len(tb)
    if n==16:
        tb+=struct.pack('<II', XPACI(16), BR(16))
    else:
        tb+=struct.pack('<III', MOV16(n), XPACI(16), BR(16))
d[cave_fo:cave_fo+len(tb)]=tb
print('trampolines bytes',len(tb))
BRKEYS={0xD61F0800,0xD61F0C00,0xD71F0800,0xD71F0C00}
BLRKEYS={0xD63F0800,0xD63F0C00,0xD73F0800,0xD73F0C00}
total=0
for vm,f in ents:
    s2,_=parse(d,f)
    for name,va,vs,segfo,fs,prot in s2:
        if not (prot & 4) or fs==0: continue
        for off in range(segfo, segfo+fs-3, 4):
            w=struct.unpack_from('<I',d,off)[0]
            key=w & 0xFFFFFC00
            if key not in BRKEYS and key not in BLRKEYS: continue
            rn=(w>>5)&31
            if rn==31: continue
            pc=va+(off-segfo)
            tgt=cave_va+offs[rn]
            imm=((tgt-pc)>>2)&0x3FFFFFF
            word=(0x94000000 if key in BLRKEYS else 0x14000000)|imm
            struct.pack_into('<I',d,off,word); total+=1
print('sites patched',total)
open(dst,'wb').write(bytes(d))
print('wrote',dst)