import struct, lzma, uuid, zlib, os, hashlib

WORK='/mnt/g/ios26/work'
os.makedirs(WORK, exist_ok=True)
XREF='/home/g12233/mu-silicium-miro/Build/miroPkg/RELEASE_CLANGPDB/FV/Guid.xref'
names={}
for line in open(XREF, errors='replace'):
    p=line.split()
    if len(p)>=2: names[p[0].lower()]=p[1]

def load_fd_from_img(p):
    d=open(p,'rb').read(); ks=struct.unpack('<I',d[8:12])[0]
    dec=zlib.decompressobj(16+zlib.MAX_WBITS); out=dec.decompress(d[0x1000:0x1000+ks])+dec.flush()
    return out[176:176+0x300000]

def fvmain_of(fd):
    base=fd.find(b'_FVH')-0x28
    fv_len=struct.unpack_from('<Q',fd,base+0x20)[0]
    off=base+struct.unpack_from('<H',fd,base+0x30)[0]
    while off+24 <= base+fv_len:
        t=fd[off+18]; sz=fd[off+20]|(fd[off+21]<<8)|(fd[off+22]<<16)
        if sz==0: break
        if t==0x0b:
            f=fd[off:off+sz]; s=24
            while s+4<=len(f):
                ssz=f[s]|(f[s+1]<<8)|(f[s+2]<<16); st=f[s+3]
                if ssz<4: break
                if st==0x02:
                    ga=f[s+4:s+20]; doff=struct.unpack_from('<H',f,s+20)[0]
                    if str(uuid.UUID(bytes_le=ga)).upper().startswith('EE4E5898'):
                        return lzma.LZMADecompressor(format=lzma.FORMAT_ALONE).decompress(f[s+doff:s+ssz])
                s+=(ssz+3)//4*4
        off+=(sz+7)//8*8

def parse(d,label):
    base=d.find(b'_FVH')-0x28
    fv_len=struct.unpack_from('<Q',d,base+0x20)[0]
    hdr_len=struct.unpack_from('<H',d,base+0x30)[0]
    ext=struct.unpack_from('<H',d,base+0x34)[0]
    if ext:
        esz=struct.unpack_from('<I',d,base+ext+16)[0]; start=base+((ext+esz+7)//8*8)
    else:
        start=base+((hdr_len+7)//8*8)
    off=start; files=[]
    while off+24 <= base+fv_len:
        g=d[off:off+16]
        if g==b'\xff'*16: break
        t=d[off+18]; sz=d[off+20]|(d[off+21]<<8)|(d[off+22]<<16)
        if sz==0: break
        files.append((str(uuid.UUID(bytes_le=g)).upper(),t,sz,off))
        off+=(sz+7)//8*8
    print(f'{label}: {len(files)} ffs files, covered {off-base:#x}/{fv_len:#x}')
    return files

good=fvmain_of(load_fd_from_img('/mnt/g/ios26/boot26-auto24.img'))
cur=fvmain_of(open('/home/g12233/mu-silicium-miro/Build/miroPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd','rb').read())
open(WORK+'/good_fvmain.bin','wb').write(good); open(WORK+'/cur_fvmain.bin','wb').write(cur)
gf=parse(good,'GOOD(auto24)'); cf=parse(cur,'CUR(13:48)')
gs={x[0]:x for x in gf}; cs={x[0]:x for x in cf}
print('\n=== ONLY IN GOOD (boots) ===')
for g in sorted(set(gs)-set(cs)): print('  -',names.get(g.lower(),'?'),hex(gs[g][2]))
print('\n=== ONLY IN CUR (blackscreen) ===')
for g in sorted(set(cs)-set(gs)): print('  +',names.get(g.lower(),'?'),hex(cs[g][2]))
print('\n=== SIZE CHANGES ===')
n=0
for g in sorted(set(gs)&set(cs)):
    if gs[g][2]!=cs[g][2]: print('  ~',names.get(g.lower(),'?'),hex(gs[g][2]),'->',hex(cs[g][2])); n+=1
print('total size changes', n)
