#!/usr/bin/env python3
"""boot26-fixed.img surgery v5: extend inner FV, patch 42 drivers with miro originals,
add DisplayDxe + MiroProgressDxe + panel XML; repack boot image."""
import struct, lzma, os, re, gzip

G='/mnt/g/ios26'; M='/home/g12233/mu-silicium-miro'; MIRO_DRV=G+'/device/miro_uefi_drivers'

def guid_str(b):
    return (f'{int.from_bytes(b[0:4],"little"):08X}-{int.from_bytes(b[4:6],"little"):04X}-'
            f'{int.from_bytes(b[6:8],"little"):04X}-' + b[8:10].hex().upper() + '-' + b[10:16].hex().upper())

def detect_fv(data):
    for sig in [m.start() for m in re.finditer(b'_FVH', data[:4096])]:
        fvlen = struct.unpack_from('<Q', data, sig-8)[0]
        hdrlen = struct.unpack_from('<H', data, sig+8)[0]
        if 0x30 <= hdrlen <= 0x200 and 0 < fvlen <= len(data):
            return sig-40, fvlen, hdrlen
    return None

def parse_fv(fv, base, fvlen, hdrlen):
    off=base+hdrlen; end=base+fvlen; files=[]
    while off+24<=end:
        ftype=fv[off+18]
        if ftype==0xFF: break
        size=struct.unpack_from('<I',fv,off+20)[0]&0xFFFFFF; hsz=24
        if fv[off+19]&0x01:
            size=struct.unpack_from('<Q',fv,off+24)[0]; hsz=32
        if size==0 or off+size>end: break
        files.append({'off':off,'size':size,'hsz':hsz,'type':ftype,'guid':guid_str(fv[off:off+16]),'raw':bytes(fv[off:off+size])})
        off=(off+size+7)&~7
    return {'files':files,'free_start':off,'end':end}

def sections_of(raw,size,hsz=24):
    p=hsz; out=[]
    while p+4<=size:
        s=struct.unpack_from('<I',raw,p)[0]; ssize=s&0xFFFFFF; stype=(s>>24)&0xFF
        if ssize<4 or p+ssize>size: break
        out.append({'off':p,'size':ssize,'type':stype,'data_off':p+4,'data_len':ssize-4})
        p=(p+ssize+3)&~3
    return out

def ui_name(raw,size,hsz=24):
    for s in sections_of(raw,size,hsz):
        if s['type']==0x15:
            try: return raw[s['data_off']:s['data_off']+s['data_len']].decode('utf-16-le').split(chr(0))[0]
            except Exception: return None
    return None

def fd_parts(fd):
    outer=parse_fv(fd,0,struct.unpack_from('<Q',fd,32)[0],struct.unpack_from('<H',fd,48)[0])
    for f in outer['files']:
        if f['type']!=0x0B: continue
        for s in sections_of(f['raw'],f['size']):
            if s['type']!=0x02: continue
            base=f['off']+s['off']
            lzguid=fd[base+4:base+20]; dataoff=struct.unpack_from('<H',fd,base+20)[0]
            payload=fd[base+dataoff:f['off']+s['off']+s['size']]
            inner=bytearray(lzma.decompress(payload))
            b,fvlen,hdrlen=detect_fv(inner)
            return outer,inner,b,fvlen,hdrlen,lzguid,dataoff
    raise RuntimeError('no FV image')

def lzma_pack(data):
    filt=[{'id':lzma.FILTER_LZMA1,'dict_size':1<<24,'lc':3,'lp':0,'pb':2,'mode':lzma.MODE_NORMAL,'nice_len':128,'mf':lzma.MF_BT4,'depth':0}]
    raw=lzma.compress(data,format=lzma.FORMAT_RAW,filters=filt)
    return bytes([0x5D])+struct.pack('<I',1<<24)+struct.pack('<Q',len(data))+raw

def build_ffs(guid, ftype, secs):
    body=b''
    for stype,data in secs:
        total=4+len(data)
        body+=struct.pack('<I',(total&0xFFFFFF)|(stype<<24))+data
        if len(body)%4: body+=b'\x00'*(4-len(body)%4)
    size=24+len(body)
    hdr=bytearray(guid+b'\x00\x00'+bytes([ftype,0x00])+struct.pack('<I',size)[:3]+b'\xF8')
    tmp=bytearray(hdr); tmp[16]=0; tmp[17]=0
    hdr[16]=(0xF8-sum(tmp))&0xFF; hdr[17]=0xAA
    return bytes(hdr)+body

def ui_sec(n): return (0x15,n.encode('utf-16-le')+b'\x00\x00')

def fv_header_checksum(fv, base, hdrlen):
    s=0
    for i in range(base, base+hdrlen, 2):
        s += struct.unpack_from('<H', fv, i)[0]
        s &= 0xFFFF
    return s

print('=== load')
blob=open(G+'/stub/boot26_blob.bin','rb').read()
shim=blob[:0xb0]; fd26=bytearray(blob[0xb0:0xb0+0x300000]); esp=blob[0x3000b0:0x3000b0+327680*512]
o26,inner26,b26,fvlen26,hdrlen26,lzguid,dataoff=fd_parts(bytes(fd26))
i26=parse_fv(bytes(inner26),b26,fvlen26,hdrlen26)
print(f'inner files {len(i26["files"])} free_start 0x{i26["free_start"]:x} end 0x{i26["end"]:x}')

print('=== replace PE32 with miro originals')
miro_pe={}
for fn in os.listdir(MIRO_DRV):
    if fn.endswith('.efi'):
        g=fn[:-4].split('__')[-1].upper(); miro_pe[g]=open(MIRO_DRV+'/'+fn,'rb').read()
replaced=[]; skipped=[]; unknown=0
for f in i26['files']:
    nm=ui_name(f['raw'],f['size'],f['hsz']) or ''
    if any(x in nm for x in ('BdsDxe','DxeCore','UniXNU','unixnu')): continue
    g=f['guid']
    if g not in miro_pe: unknown+=1; continue
    secs=sections_of(f['raw'],f['size'],f['hsz'])
    pe=next((s for s in secs if s['type']==0x10),None)
    if not pe: skipped.append((nm,g,'no-pe')); continue
    new=miro_pe[g]
    if len(new)>pe['data_len']: skipped.append((nm,g,len(new),pe['data_len'])); continue
    p=f['off']+pe['data_off']
    inner26[p:p+len(new)]=new
    inner26[p+len(new):p+pe['data_len']]=b'\x00'*(pe['data_len']-len(new))
    replaced.append(nm or g)
print('replaced',len(replaced),'skipped',len(skipped),'unknown',unknown)

print('=== extend inner FV and add new modules')
EXT=0x80000
old_free=i26['free_start']; old_end=i26['end']
new_fvlen=fvlen26+EXT
# grow bytearray: FV region + trailing 8 bytes
inner26.extend(b'\xff'*EXT)
new_end=b26+new_fvlen
inner26[old_end:new_end]=b'\xff'*(new_end-old_end)
# update FvLength at base+32, NumBlocks at base+64 (block length 0x1000)
struct.pack_into('<Q',inner26,b26+32,new_fvlen)
nblk=struct.unpack_from('<I',inner26,b26+56)[0]
blen=struct.unpack_from('<I',inner26,b26+60)[0]
assert blen==0x1000, hex(blen)
struct.pack_into('<I',inner26,b26+56,nblk+EXT//blen)
# recompute header checksum (zero field at base+50 first)
struct.pack_into('<H',inner26,b26+50,0)
csum=fv_header_checksum(bytes(inner26),b26,hdrlen26)
struct.pack_into('<H',inner26,b26+50,(-csum)&0xFFFF)
print(f'extended FV: fvlen 0x{new_fvlen:x} numblocks {nblk}->{nblk+EXT//0x1000}')

disp_pe=open(M+'/Binaries/miro/QcomPkg/Drivers/DisplayDxe/DisplayDxe.efi','rb').read()
disp_depex=open(M+'/Binaries/miro/QcomPkg/Drivers/DisplayDxe/DisplayDxe.depex','rb').read()
prog_pe=open(M+'/Build/miroPkg/RELEASE_CLANGPDB/AARCH64/MiroProgressDxe.efi','rb').read()
gop=bytes.fromhex('DEA9429023DC384A96FB7ADED080516A')  # 9042A9DE-23DC-4A38-96FB-7ADED080516A little endian
prog_depex=bytes([0x02])+gop+bytes([0x08])
disp_ffs=build_ffs(bytes.fromhex('2F023841C706794F9C947E33B511A4E7'),0x07,[ui_sec('DisplayDxe'),(0x13,disp_depex),(0x10,disp_pe)])
prog_ffs=build_ffs(bytes.fromhex('421F3C6A7E9B1D4C8E552C0B9D4A7F22'),0x07,[ui_sec('MiroProgressDxe'),(0x13,prog_depex),(0x10,prog_pe)])
xml=open(G+'/device/miro-panel-120hz.xml','rb').read()
xml1=xml.replace(b'<PanelName>miro-o11u-120hz</PanelName>',b'<PanelName>o11u_42_02_0b</PanelName>')
xml2=xml.replace(b'<PanelName>miro-o11u-120hz</PanelName>',b'<PanelName>o11u_42_02_0a</PanelName>')
pan1=build_ffs(os.urandom(16),0x02,[ui_sec('o11u_42_02_0b_dsc_cmd.xml'),(0x19,xml1)])
pan2=build_ffs(os.urandom(16),0x02,[ui_sec('o11u_42_02_0a_dsc_cmd.xml'),(0x19,xml2)])
cursor=old_free
for raw,label in ((disp_ffs,'DisplayDxe'),(prog_ffs,'MiroProgressDxe'),(pan1,'panel o11u_42_02_0b'),(pan2,'panel o11u_42_02_0a')):
    cursor=(cursor+7)&~7
    assert cursor+len(raw)<=new_end, label
    inner26[cursor:cursor+len(raw)]=raw
    print(f'  add {label} @0x{cursor:x} {len(raw)}B')
    cursor+=len(raw)
if cursor<new_end: inner26[cursor:new_end]=b'\xff'*(new_end-cursor)

print('=== recompress + rebuild outer FV')
new_inner=bytes(inner26)
new_lz=lzma_pack(new_inner)
print('inner',len(new_inner),'lzma',len(new_lz))
assert lzma.decompress(new_lz)==new_inner
sec=struct.pack('<I',((0x18+len(new_lz))&0xFFFFFF)|(0x02<<24))+lzguid+struct.pack('<HH',0x18,0x1)+new_lz
ffs_size=24+len(sec)
f1hdr=o26['files'][1]['raw'][:24]
hdr=bytearray(f1hdr[:16]+b'\x00\x00'+bytes([0x0B,0x00])+struct.pack('<I',ffs_size)[:3]+b'\xF8')
hdr[16]=(0xAA+sum(hdr))&0xFF; hdr[17]=(0xAA+sum(sec))&0xFF
file1=bytes(hdr)+sec
f0=o26['files'][0]
outer=bytearray(fd26)
outer[0x48:0x48+f0['size']]=f0['raw']
f1off=max((f0['off']+((f0['size']+7)&~7)),0xe000)
outer[f1off:f1off+len(file1)]=file1
fa=f1off+len(file1)
assert fa<=0x300000, 'outer overflow'
outer[fa:0x300000]=b'\xff'*(0x300000-fa)
new_fd=bytes(outer); open(G+'/boot26_fixed_fd.bin','wb').write(new_fd)
print('new fd',len(new_fd),'outer free',0x300000-fa)

print('=== verify')
import uefi_firmware
fw=uefi_firmware.AutoParser(new_fd).parse(); cnt=[0]
def walk(o):
    d=getattr(o,'data',None)
    if isinstance(d,(bytes,bytearray)) and d[:2]==b'MZ': cnt[0]+=1
    for c in getattr(o,'objects',[]) or []: walk(c)
walk(fw); print('PE32 in new FD',cnt[0])

print('=== pack boot image')
new_blob=shim+new_fd+esp
new_gz=gzip.compress(new_blob,9)
orig=open(G+'/boot26.img','rb').read()
dtb=orig[28155612:28155612+3104]
kernel=new_gz+dtb
hb=bytearray(orig[:4096]); struct.pack_into('<I',hb,8,len(kernel))
out=bytes(hb)+kernel; out+=b'\x00'*((-len(out))%4096)
open(G+'/boot26-fixed.img','wb').write(out)
print('boot26-fixed.img',len(out))
print('DONE')