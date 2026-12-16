#!/usr/bin/env python3
"""boot26-fixed v8: rebuild inner FV file area with ALL miro drivers (no size limits),
add DisplayDxe, MiroProgressDxe, panel XMLs, then repack boot image."""
import struct, lzma, os, re, gzip
G='/mnt/g/ios26'; M='/home/g12233/mu-silicium-miro'; MIRO_DRV=G+'/device/miro_uefi_drivers'

def gs(b):
    return (f'{int.from_bytes(b[0:4],"little"):08X}-{int.from_bytes(b[4:6],"little"):04X}-{int.from_bytes(b[6:8],"little"):04X}-' + b[8:10].hex().upper() + '-' + b[10:16].hex().upper())
def detect_fv(data):
    for sig in [m.start() for m in re.finditer(b'_FVH', data[:4096])]:
        fvlen=struct.unpack_from('<Q',data,sig-8)[0]; hdrlen=struct.unpack_from('<H',data,sig+8)[0]
        if 0x30<=hdrlen<=0x200 and 0<fvlen<=len(data): return sig-40,fvlen,hdrlen
    return None
def parse_fv(fv, base, fvlen, hdrlen):
    off=base+hdrlen; end=base+fvlen; files=[]
    while off+24<=end:
        ftype=fv[off+18]
        if ftype==0xFF: break
        size=struct.unpack_from('<I',fv,off+20)[0]&0xFFFFFF; hsz=24
        if fv[off+19]&0x01: size=struct.unpack_from('<Q',fv,off+24)[0]; hsz=32
        if size==0 or off+size>end: break
        files.append({'off':off,'size':size,'hsz':hsz,'type':ftype,'guid':gs(fv[off:off+16]),'raw':bytes(fv[off:off+size])})
        off=(off+size+7)&~7
    return {'files':files,'free_start':off,'end':end}
def sections_of(raw,size,hsz=24):
    p=hsz; out=[]
    while p+4<=size:
        s=struct.unpack_from('<I',raw,p)[0]; ss=s&0xFFFFFF; st=(s>>24)&0xFF
        if ss<4 or p+ss>size: break
        out.append({'off':p,'size':ss,'type':st,'data':raw[p+4:p+ss]}); p=(p+ss+3)&~3
    return out
def ui_name(raw,size,hsz=24):
    for s in sections_of(raw,size,hsz):
        if s['type']==0x15:
            try: return s['data'].decode('utf-16-le').split(chr(0))[0]
            except Exception: return None
    return None
def fd_parts(fd):
    outer=parse_fv(fd,0,struct.unpack_from('<Q',fd,32)[0],struct.unpack_from('<H',fd,48)[0])
    for f in outer['files']:
        if f['type']!=0x0B: continue
        for s in sections_of(f['raw'],f['size']):
            if s['type']!=0x02: continue
            base=f['off']+s['off']; lzguid=fd[base+4:base+20]; doff=struct.unpack_from('<H',fd,base+20)[0]
            payload=fd[base+doff:f['off']+s['off']+s['size']]
            inner=bytearray(lzma.decompress(payload)); b,fvlen,hdrlen=detect_fv(inner)
            return outer,inner,b,fvlen,hdrlen,lzguid,doff
    raise RuntimeError('no FV image')
def lzma_pack(data):
    filt=[{'id':lzma.FILTER_LZMA1,'dict_size':1<<24,'lc':3,'lp':0,'pb':2,'mode':lzma.MODE_NORMAL,'nice_len':128,'mf':lzma.MF_BT4,'depth':0}]
    raw=lzma.compress(data,format=lzma.FORMAT_RAW,filters=filt)
    return bytes([0x5D])+struct.pack('<I',1<<24)+struct.pack('<Q',len(data))+raw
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
def ui_sec(n): return (0x15,n.encode('utf-16-le')+b'\x00\x00')

blob=open(G+'/stub/boot26_blob.bin','rb').read()
shim=blob[:0xb0]; fd26=bytearray(blob[0xb0:0xb0+0x300000]); esp=blob[0x3000b0:0x3000b0+327680*512]
o26,inner26,b26,fvlen26,hdrlen26,lzguid,doff=fd_parts(bytes(fd26))
i26=parse_fv(bytes(inner26),b26,fvlen26,hdrlen26)
print(f'inner files {len(i26["files"])} hdrlen {hdrlen26}')
miro_pe={}
for fn in os.listdir(MIRO_DRV):
    if fn.endswith('.efi'): miro_pe[fn[:-4].split('__')[-1].upper()]=open(MIRO_DRV+'/'+fn,'rb').read()
print('miro pe',len(miro_pe))

# header bytes (excluding variable fvlen/numblocks/checksum) copied from original
hdr_area=bytearray(inner26[b26:b26+hdrlen26])
new_files=[]; replaced=[]; skipped=[]
for f in i26['files']:
    nm=ui_name(f['raw'],f['size'],f['hsz']) or ''
    g=f['guid']; raw=f['raw']
    if not any(x in nm for x in ('BdsDxe','DxeCore','UniXNU','unixnu')) and g in miro_pe:
        secs=sections_of(raw,f['size'],f['hsz'])
        if any(s['type']==0x10 for s in secs):
            newsecs=[]
            for s in secs:
                if s['type']==0x10: newsecs.append((0x10, miro_pe[g]))
                else: newsecs.append((s['type'], s['data']))
            new_files.append(build_ffs(raw[:16], f['type'], newsecs))
            replaced.append(nm or g); continue
    new_files.append(raw)
print('replaced',len(replaced))
disp_pe=open(M+'/Binaries/miro/QcomPkg/Drivers/DisplayDxe/DisplayDxe.efi','rb').read()
disp_depex=open(M+'/Binaries/miro/QcomPkg/Drivers/DisplayDxe/DisplayDxe.depex','rb').read()
prog_pe=open(M+'/Build/miroPkg/RELEASE_CLANGPDB/AARCH64/MiroProgressDxe.efi','rb').read()
gop=bytes.fromhex('DEA9429023DC384A96FB7ADED080516A')
xml=open(G+'/device/miro-panel-120hz.xml','rb').read()
adds=[
 ('DisplayDxe','4138022F-06C7-4F79-9C94-7E33B511A4E7',0x07,[ui_sec('DisplayDxe'),(0x13,disp_depex),(0x10,disp_pe)]),
 ('MiroProgressDxe','6A3C1F42-9B7E-4C1D-8E55-2C0B9D4A7F22',0x07,[ui_sec('MiroProgressDxe'),(0x13,bytes([0x02])+gop+bytes([0x08])),(0x10,prog_pe)]),
 ('panel o11u_42_02_0b','0B2A1C3D-4E5F-4A6B-8C7D-9E0F1A2B3C4D',0x02,[ui_sec('o11u_42_02_0b_dsc_cmd.xml'),(0x19,xml.replace(b'<PanelName>miro-o11u-120hz</PanelName>',b'<PanelName>o11u_42_02_0b</PanelName>'))]),
 ('panel o11u_42_02_0a','0A2B1C3D-4E5F-4A6B-8C7D-9E0F1A2B3C4C',0x02,[ui_sec('o11u_42_02_0a_dsc_cmd.xml'),(0x19,xml.replace(b'<PanelName>miro-o11u-120hz</PanelName>',b'<PanelName>o11u_42_02_0a</PanelName>'))]),
]
for label,ghex,ftype,secs in adds:
    new_files.append(build_ffs(bytes.fromhex(ghex.replace('-','')), ftype, secs))
    print('  added',label)

# assemble new FV: header + files + free space; pad to block 0x1000
body=b''
for raw in new_files:
    body += raw + b'\x00'*((-len(raw))%8)
total=hdrlen26+len(body)
new_fvlen=(total+0xFFF)//0x1000*0x1000
pad=new_fvlen-total
newfv=bytearray(hdr_area)+body+b'\xff'*pad
struct.pack_into('<Q',newfv,32,new_fvlen)
struct.pack_into('<I',newfv,56,new_fvlen//0x1000)
struct.pack_into('<H',newfv,50,0)
s=0
for i in range(0,hdrlen26,2): s=(s+struct.unpack_from('<H',newfv,i)[0])&0xFFFF
struct.pack_into('<H',newfv,50,(-s)&0xFFFF)
print(f'new inner FV len 0x{new_fvlen:x} (+{new_fvlen-fvlen26} vs orig)')
new_inner=b"\x04\x00\x00\x19"+struct.pack("<I",((4+new_fvlen)&0xFFFFFF)|(0x17<<24))+bytes(newfv)

new_lz=lzma_pack(new_inner)
print('lzma',len(new_lz))
assert lzma.decompress(new_lz)==new_inner
sec=struct.pack('<I',((0x18+len(new_lz))&0xFFFFFF)|(0x02<<24))+lzguid+struct.pack('<HH',0x18,0x1)+new_lz
ffs_size=24+len(sec)
f1h=o26['files'][1]['raw'][:24]
hdr=bytearray(f1h[:16]+b'\x00\x00'+bytes([0x0B,0x00])+struct.pack('<I',ffs_size)[:3]+b'\xF8')
tmp=bytearray(hdr); tmp[16]=0; tmp[17]=0
hdr[16]=(0xF8-sum(tmp))&0xFF; hdr[17]=0xAA
file1=bytes(hdr)+sec
f0=o26['files'][0]; outer=bytearray(fd26)
outer[0x48:0x48+f0['size']]=f0['raw']
f1off=max((f0['off']+((f0['size']+7)&~7)),0xe000)
outer[f1off:f1off+len(file1)]=file1; fa=f1off+len(file1)
assert fa<=0x300000, 'outer overflow'
outer[fa:0x300000]=b'\xff'*(0x300000-fa)
new_fd=bytes(outer); open(G+'/boot26_fixed_fd.bin','wb').write(new_fd)
print('new fd',len(new_fd),'outer free',0x300000-fa)
import uefi_firmware
fw=uefi_firmware.AutoParser(new_fd).parse(); cnt=[0]
def walk(o):
    d=getattr(o,'data',None)
    if isinstance(d,(bytes,bytearray)) and d[:2]==b'MZ': cnt[0]+=1
    for c in getattr(o,'objects',[]) or []: walk(c)
walk(fw); print('PE32 in new FD',cnt[0])
new_blob=shim+new_fd+esp
new_gz=gzip.compress(new_blob,9)
orig=open(G+'/boot26.img','rb').read()
dtb=orig[28155612:28155612+3104]
kernel=new_gz+dtb
hb=bytearray(orig[:4096]); struct.pack_into('<I',hb,8,len(kernel))
out=bytes(hb)+kernel; out+=b'\x00'*((-len(out))%4096)
open(G+'/boot26-fixed.img','wb').write(out)
print('boot26-fixed.img',len(out),'gzip',len(new_gz))
print('DONE')