import struct, lzma, re, sys
G='/mnt/g/ios26'
def detect_fv(data):
    for m in re.finditer(b'_FVH', data[:4096]):
        sig=m.start(); fvlen=struct.unpack_from('<Q',data,sig-8)[0]; hdrlen=struct.unpack_from('<H',data,sig+8)[0]
        if 0x30<=hdrlen<=0x200 and 0<fvlen<=len(data): return sig-40,fvlen,hdrlen
def parse_fv(fv, base, fvlen, hdrlen):
    off=base+hdrlen; end=base+fvlen; files=[]
    while off+24<=end:
        ftype=fv[off+18]
        if ftype==0xFF: break
        size=struct.unpack_from('<I',fv,off+20)[0]&0xFFFFFF; hsz=24
        if fv[off+19]&0x01: size=struct.unpack_from('<Q',fv,off+24)[0]; hsz=32
        if size==0 or off+size>end: break
        files.append({'off':off,'size':size,'hsz':hsz,'type':ftype,'raw':bytes(fv[off:off+size])})
        off=(off+size+7)&~7
    return files
def sections_of(raw,size,hsz=24):
    p=hsz; out=[]
    while p+4<=size:
        s=struct.unpack_from('<I',raw,p)[0]; ss=s&0xFFFFFF; st=(s>>24)&0xFF
        if ss<4 or p+ss>size: break
        out.append({'off':p,'size':ss,'type':st,'data':raw[p+4:p+ss]}); p=(p+ss+3)&~3
    return out
def lzma_pack(data):
    filt=[{'id':lzma.FILTER_LZMA1,'dict_size':1<<24,'lc':3,'lp':0,'pb':2,'mode':lzma.MODE_NORMAL,'nice_len':128,'mf':lzma.MF_BT4,'depth':0}]
    raw=lzma.compress(data,format=lzma.FORMAT_RAW,filters=filt)
    return bytes([0x5D])+struct.pack('<I',1<<24)+struct.pack('<Q',len(data))+raw
cfgpath=sys.argv[1] if len(sys.argv)>1 else G+'/builtin_cfg.txt'
cfg=open(cfgpath,'rb').read()
fd=bytearray(open(G+'/boot26_fixed_fd.bak-nocfg','rb').read())
outer=parse_fv(fd,0,struct.unpack_from('<Q',fd,32)[0],struct.unpack_from('<H',fd,48)[0])
inner=None; lzguid=None
for f in outer:
    if f['type']!=0x0B: continue
    for s in sections_of(f['raw'],f['size']):
        if s['type']==2:
            base=f['off']+s['off']; doff=struct.unpack_from('<H',fd,base+20)[0]
            lzguid=fd[base+4:base+20]
            inner=bytearray(lzma.decompress(fd[base+doff:f['off']+s['off']+s['size']]))
            break
    break
b,fvlen,hdrlen=detect_fv(inner)
idx=bytes(inner).find(b'version = 1')
end=bytes(inner).find(b'\x00', idx)
orig=bytes(inner[idx:end])
L=len(orig)
if len(cfg)>L: raise SystemExit(f'config {len(cfg)} > slot {L}')
pad=L-len(cfg)
line=b'# pad'
while len(line)+1 < pad: line+=b'= '
if len(line)+1 > pad: line=line[:max(1,pad-1)]
repl=cfg+line+b'\n' if pad>0 else cfg
repl=repl[:L].ljust(L, b' ')
assert len(repl)==L
inner[idx:idx+L]=repl
new_inner=bytes(inner)  # decompressed payload already carries the 8-byte prefix and FV image section header
lz=lzma_pack(new_inner)
sec=struct.pack('<I',((0x18+len(lz))&0xFFFFFF)|(2<<24))+lzguid+struct.pack('<HH',0x18,0x1)+lz
ffs_size=24+len(sec)
f1h=outer[1]['raw'][:24]
hdr=bytearray(f1h[:16]+b'\x00\x00'+bytes([0x0B,0x00])+struct.pack('<I',ffs_size)[:3]+b'\xF8')
tmp=bytearray(hdr); tmp[16]=0; tmp[17]=0
hdr[16]=(0xF8-sum(tmp))&0xFF; hdr[17]=0xAA
file1=bytes(hdr)+sec
f0=outer[0]; out=bytearray(fd)
out[0x48:0x48+len(f0['raw'])]=f0['raw']
f1off=max(0x48+((len(f0['raw'])+7)&~7),0xe000)
out[f1off:f1off+len(file1)]=file1
fa=f1off+len(file1); assert fa<=0x300000
out[fa:0x300000]=b'\xff'*(0x300000-fa)
open(G+'/boot26_cfg_fd.bin','wb').write(bytes(out))
print('builtin config patched len',L,'cfg',len(cfg),'fd written')