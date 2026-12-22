#!/usr/bin/env python3
import struct, lzma, re, sys
G='/mnt/g/ios26'
APP=G+'/boot26_esp/EFI/UniXNU/Payloads/MiroWdtTest.efi'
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
        files.append({'off':off,'size':size,'hsz':hsz,'type':ftype,'guid':bytes(fv[off:off+16]),'raw':bytes(fv[off:off+size])})
        off=(off+size+7)&~7
    return files,off
def sections_of(raw,size,hsz=24):
    p=hsz; out=[]
    while p+4<=size:
        s=struct.unpack_from('<I',raw,p)[0]; ss=s&0xFFFFFF; st=(s>>24)&0xFF
        if ss<4 or p+ss>size: break
        out.append({'off':p,'size':ss,'type':st,'data':raw[p+4:p+ss]}); p=(p+ss+3)&~3
    return out
def build_ffs(guid,ftype,secs):
    body=b''
    for st,data in secs:
        total=4+len(data); body+=struct.pack('<I',(total&0xFFFFFF)|(st<<24))+data
        if len(body)%4: body+=b'\x00'*(4-len(body)%4)
    size=24+len(body)
    hdr=bytearray(guid+b'\x00\x00'+bytes([ftype,0x00])+struct.pack('<I',size)[:3]+b'\xF8')
    tmp=bytearray(hdr); tmp[16]=0; tmp[17]=0
    hdr[16]=(0xF8-sum(tmp))&0xFF; hdr[17]=0xAA
    return bytes(hdr)+body
def ui_name(secs):
    for s in secs:
        if s['type']==0x15:
            try: return s['data'].decode('utf-16-le').split(chr(0))[0]
            except: return None
    return None
def lzma_pack(data):
    filt=[{'id':lzma.FILTER_LZMA1,'dict_size':1<<24,'lc':3,'lp':0,'pb':2,'mode':lzma.MODE_NORMAL,'nice_len':128,'mf':lzma.MF_BT4,'depth':0}]
    raw=lzma.compress(data,format=lzma.FORMAT_RAW,filters=filt)
    return bytes([0x5D])+struct.pack('<I',1<<24)+struct.pack('<Q',len(data))+raw

app=open(APP,'rb').read()
print('app pe',len(app))
fd=bytearray(open(G+'/boot26_fixed_fd.bak-nocfg','rb').read())
outer_files,_=parse_fv(fd,0,struct.unpack_from('<Q',fd,32)[0],struct.unpack_from('<H',fd,48)[0])
inner=None; lzguid=None
for f in outer_files:
    if f['type']!=0x0B: continue
    for s in sections_of(f['raw'],f['size']):
        if s['type']==2:
            base=f['off']+s['off']
            lzguid=fd[base+4:base+20]; doff=struct.unpack_from('<H',fd,base+20)[0]
            payload=fd[base+doff:f['off']+s['off']+s['size']]
            inner=lzma.decompress(payload)
            break
    break
b,fvlen,hdrlen=detect_fv(inner)
hdr_area=bytearray(inner[b:b+hdrlen])
files,_=parse_fv(inner,b,fvlen,hdrlen)
print('inner files',len(files))
new_files=[]; replaced=False
for f in files:
    secs=sections_of(f['raw'],f['size'],f['hsz'])
    nm=ui_name(secs)
    if (nm=='UniXNU') and not replaced:
        newsecs=[]
        for s in secs:
            if s['type']==0x10: newsecs.append((0x10, app))
            else: newsecs.append((s['type'], s['data']))
        new_files.append(build_ffs(f['guid'], f['type'], newsecs)); replaced=True
        print('replaced UniXNU PE at file off',hex(f['off']))
    else:
        new_files.append(f['raw'])
assert replaced
body=b''
for raw in new_files: body+=raw+b'\x00'*((-len(raw))%8)
total=hdrlen+len(body); new_fvlen=(total+0xFFF)//0x1000*0x1000
newfv=bytearray(hdr_area)+body+b'\xff'*(new_fvlen-total)
struct.pack_into('<Q',newfv,32,new_fvlen)
struct.pack_into('<I',newfv,56,new_fvlen//0x1000)
struct.pack_into('<H',newfv,50,0)
sd=0
for i in range(0,hdrlen,2): sd=(sd+struct.unpack_from('<H',newfv,i)[0])&0xFFFF
struct.pack_into('<H',newfv,50,(-sd)&0xFFFF)
new_inner=b'\x04\x00\x00\x19'+struct.pack('<I',((4+len(newfv))&0xFFFFFF)|(0x17<<24))+bytes(newfv)
lz=lzma_pack(new_inner)
assert lzma.decompress(lz)==new_inner
sec=struct.pack('<I',((0x18+len(lz))&0xFFFFFF)|(2<<24))+lzguid+struct.pack('<HH',0x18,0x1)+lz
ffs_size=24+len(sec)
f1=outer_files[1]
hdr=bytearray(f1['guid']+b'\x00\x00'+bytes([0x0B,0x00])+struct.pack('<I',ffs_size)[:3]+b'\xF8')
tmp=bytearray(hdr); tmp[16]=0; tmp[17]=0
hdr[16]=(0xF8-sum(tmp))&0xFF; hdr[17]=0xAA
file1=bytes(hdr)+sec
f0=outer_files[0]; out=bytearray(fd)
out[0x48:0x48+len(f0['raw'])]=f0['raw']
f1off=max(0x48+((len(f0['raw'])+7)&~7),0xe000)
out[f1off:f1off+len(file1)]=file1
fa=f1off+len(file1); assert fa<=0x300000, hex(fa)
out[fa:0x300000]=b'\xff'*(0x300000-fa)
open(G+'/boot26_app_fd.bin','wb').write(bytes(out))
print('wrote boot26_app_fd.bin',len(out),'inner fv',hex(new_fvlen))