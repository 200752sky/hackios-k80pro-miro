import struct
src='/mnt/g/ios26/boot26_kernel.macho'
dst='/mnt/g/ios26/kernel_tramp.macho'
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
# find cave in com.apple.kernel __TEXT_EXEC
kern_entry=[e for e in ents if e[0]==0xfffffff007584000][0]
ksegs,_=parse(d,kern_entry[1])
cave=None
for va,vs,segfo,fs,prot in ksegs:
    if not (prot & 4) or fs==0: continue
    blob=d[segfo:segfo+fs]
    idx=len(blob)
    while idx>0 and blob[idx-1]==0: idx-=1
    if len(blob)-idx >= 0x400:
        off=(idx+15)&~15
        cave=(va+off, segfo+off)
        print('cave in',hex(va),'va',hex(cave[0]),'fo',hex(cave[1]))
        break
if cave is None: raise SystemExit('no cave')
cave_va, cave_fo = cave
XPACI=lambda n: 0xDAC143E0 | n
BR=lambda n: 0xD61F0000 | (n<<5)
# 31 trampolines: xpaci xN; br xN
tb=bytearray()
for n in range(31):
    tb+=struct.pack('<II', XPACI(n), BR(n))
d[cave_fo:cave_fo+len(tb)]=tb
print('trampolines',len(tb),'bytes at',hex(cave_va))
BRKEYS={0xD61F0800,0xD61F0C00,0xD71F0800,0xD71F0C00}
BLRKEYS={0xD63F0800,0xD63F0C00,0xD73F0800,0xD73F0C00}
total=0
for vm,f in ents:
    s2,_=parse(d,f)
    for va,vs,segfo,fs,prot in s2:
        if not (prot & 4) or fs==0: continue
        for off in range(segfo, segfo+fs-3, 4):
            w=struct.unpack_from('<I',d,off)[0]
            key=w & 0xFFFFFC00
            if key not in BRKEYS and key not in BLRKEYS: continue
            rn=(w>>5)&31
            if rn==31: continue
            pc=va+(off-segfo)
            tgt=cave_va+rn*8
            imm=((tgt-pc)>>2)&0x3FFFFFF
            word=(0x94000000 if key in BLRKEYS else 0x14000000)|imm
            struct.pack_into('<I',d,off,word); total+=1
print('sites patched',total)
open(dst,'wb').write(bytes(d))
print('wrote',dst)