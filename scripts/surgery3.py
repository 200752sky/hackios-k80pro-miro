#!/usr/bin/env python3
"""boot26-fixed.img surgery v3 (correct FFS large-file parsing)."""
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

def ffs_size(data, off, end):
    size = struct.unpack_from('<I', data, off+20)[0] & 0xFFFFFF
    attr = data[off+19]
    hsz = 24
    if attr & 0x01:
        size = struct.unpack_from('<Q', data, off+24)[0]
        hsz = 32
    if size == 0 or off + size > end: return None, hsz
    return size, hsz

def parse_fv(fv, base, fvlen, hdrlen):
    off = base + hdrlen; end = base + fvlen; files = []
    while off + 24 <= end:
        ftype = fv[off+18]
        if ftype == 0xFF: break
        size, hsz = ffs_size(fv, off, end)
        if size is None: break
        files.append({'off': off, 'size': size, 'hsz': hsz, 'type': ftype,
                      'guid': guid_str(fv[off:off+16]), 'raw': bytes(fv[off:off+size])})
        off = (off + size + 7) & ~7
    return {'files': files, 'free_start': off, 'end': end}

def sections_of(raw, size, hsz=24):
    p = hsz; out = []
    while p + 4 <= size:
        s = struct.unpack_from('<I', raw, p)[0]
        ssize = s & 0xFFFFFF; stype = (s >> 24) & 0xFF
        if ssize < 4 or p + ssize > size: break
        out.append({'off': p, 'size': ssize, 'type': stype, 'data_off': p+4, 'data_len': ssize-4})
        p = (p + ssize + 3) & ~3
    return out

def ui_name(raw, size, hsz=24):
    for s in sections_of(raw, size, hsz):
        if s['type'] == 0x15:
            try: return raw[s['data_off']:s['data_off']+s['data_len']].decode('utf-16-le').split(chr(0))[0]
            except Exception: return None
    return None

def fd_parts(fd):
    outer = parse_fv(fd, 0, struct.unpack_from('<Q', fd, 32)[0], struct.unpack_from('<H', fd, 48)[0])
    for f in outer['files']:
        if f['type'] != 0x0B: continue
        for s in sections_of(f['raw'], f['size'], f['hsz']):
            if s['type'] != 0x02: continue
            base = f['off'] + s['off']
            lzguid = fd[base+4:base+20]
            dataoff = struct.unpack_from('<H', fd, base+20)[0]
            payload = fd[base+dataoff : f['off'] + s['off'] + s['size']]
            inner = bytearray(lzma.decompress(payload))
            b, fvlen, hdrlen = detect_fv(inner)
            return outer, inner, b, fvlen, hdrlen, lzguid, dataoff
    raise RuntimeError('no FV image section')

def lzma_compress_edk2(data):
    filt = [{'id': lzma.FILTER_LZMA1, 'dict_size': 1<<24, 'lc': 3, 'lp': 0, 'pb': 2,
             'mode': lzma.MODE_NORMAL, 'nice_len': 128, 'mf': lzma.MF_BT4, 'depth': 0}]
    return lzma.compress(data, format=lzma.FORMAT_ALONE, filters=filt)

def build_ffs(guid_bytes, ftype, secs):
    body = b''
    for stype, data in secs:
        total = 4 + len(data)
        body += struct.pack('<I', (total & 0xFFFFFF) | (stype << 24)) + data
        if len(body) % 4: body += b'\x00' * (4 - len(body) % 4)
    size = 24 + len(body)
    hdr = bytearray(guid_bytes + b'\x00\x00' + bytes([ftype, 0x00]) + struct.pack('<I', size)[:3] + b'\xF8')
    hdr[16] = (0xAA + sum(hdr)) & 0xFF
    hdr[17] = (0xAA + sum(body)) & 0xFF
    return bytes(hdr) + body

def ui_sec(name): return (0x15, name.encode('utf-16-le') + b'\x00\x00')

print('=== boot26 pieces')
blob = open(G+'/stub/boot26_blob.bin','rb').read()
shim = blob[:0xb0]; fd26 = bytearray(blob[0xb0:0xb0+0x300000]); esp = blob[0x3000b0:0x3000b0+327680*512]
o26, inner26, b26, fvlen26, hdrlen26, lzguid, dataoff = fd_parts(bytes(fd26))
i26 = parse_fv(bytes(inner26), b26, fvlen26, hdrlen26)
print(f'inner: {len(i26["files"])} files, free_start 0x{i26["free_start"]:x}, end 0x{i26["end"]:x}, free {i26["end"]-i26["free_start"]}')

print('=== miro build FD pieces')
fd_m = open(M+'/Build/miroPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd','rb').read()
om, inner_m, bm, fvlenm, hdrlenm, _, _ = fd_parts(fd_m)
im = parse_fv(bytes(inner_m), bm, fvlenm, hdrlenm)
print('miro build inner files', len(im['files']))
miro_ffs = {}; miro_names = {}
for f in im['files']:
    miro_ffs.setdefault(f['guid'], f); miro_names[f['guid']] = ui_name(f['raw'], f['size'], f['hsz'])
print('sample names', list(miro_names.values())[:8])

miro_pe = {}
for fn in os.listdir(MIRO_DRV):
    if fn.endswith('.efi'):
        g = fn[:-4].split('__')[-1].upper(); miro_pe[g] = open(MIRO_DRV+'/'+fn,'rb').read()
print('miro pe', len(miro_pe))

print('=== replace PE32 in place')
replaced=[]; bigger=[]; unk=0
for f in i26['files']:
    nm = ui_name(f['raw'], f['size'], f['hsz']) or ''
    if any(x in nm for x in ('BdsDxe','DxeCore','UniXNU','unixnu')): continue
    g=f['guid']
    if g not in miro_pe: unk+=1; continue
    secs=sections_of(f['raw'], f['size'], f['hsz'])
    pe=next((s for s in secs if s['type']==0x10), None)
    if not pe: bigger.append((nm,g,'no-pe32')); continue
    new=miro_pe[g]
    if len(new)>pe['data_len']: bigger.append((nm,g,len(new),pe['data_len'])); continue
    p=f['off']+pe['data_off']
    inner26[p:p+len(new)]=new
    inner26[p+len(new):p+pe['data_len']]=b'\x00'*(pe['data_len']-len(new))
    replaced.append(nm or g)
print('replaced',len(replaced),'skip',len(bigger),'unknown',unk)
for r in replaced[:25]: print('  repl:',r)
for b in bigger[:12]: print('  skip:',b)

print('=== append new FFS')
cursor=i26['free_start']; end=i26['end']
def append(raw,label):
    global cursor
    cursor=(cursor+7)&~7
    if cursor+len(raw)>end: raise RuntimeError('no space '+label)
    inner26[cursor:cursor+len(raw)]=raw; cursor+=len(raw); print(f'  add {label} @0x{cursor-len(raw):x} {len(raw)}B')
for guid,label in [('4138022F-06C7-4F79-9C94-7E33B511A4E7','DisplayDxe'),('6A3C1F42-9B7E-4C1D-8E55-2C0B9D4A7F22','MiroProgressDxe')]:
    src=miro_ffs.get(guid)
    if src is None: print('  MISSING',label); continue
    append(src['raw'],label+': '+str(miro_names.get(guid)))
xml=open(G+'/device/miro-panel-120hz.xml','rb').read()
for nm,panel in (('o11u_42_02_0b_dsc_cmd.xml','o11u_42_02_0b'),('o11u_42_02_0a_dsc_cmd.xml','o11u_42_02_0a')):
    body=xml.replace(b'<PanelName>miro-o11u-120hz</PanelName>', ('<PanelName>%s</PanelName>'%panel).encode())
    append(build_ffs(os.urandom(16),0x02,[ui_sec(nm),(0x19,body)]),'panel '+nm)
if cursor<end: inner26[cursor:end]=b'\xff'*(end-cursor)

print('=== rebuild outer FV + boot image')
new_inner=bytes(inner26)
new_lz=lzma_compress_edk2(new_inner)
print('new lz',len(new_lz))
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
f1off=(f0['off']+((f0['size']+7)&~7))
f1off=max(f1off,0xe000)
outer[f1off:f1off+len(file1)]=file1
fa=f1off+len(file1)
assert fa<=0x300000
outer[fa:0x300000]=b'\xff'*(0x300000-fa)
new_fd=bytes(outer)
open(G+'/boot26_fixed_fd.bin','wb').write(new_fd)
import uefi_firmware
fw=uefi_firmware.AutoParser(new_fd).parse()
cnt=[0]
def walk(o):
    d=getattr(o,'data',None)
    if isinstance(d,(bytes,bytearray)) and d[:2]==b'MZ': cnt[0]+=1
    for c in getattr(o,'objects',[]) or []: walk(c)
walk(fw)
print('new FD PE32 count',cnt[0],'fd size',len(new_fd),'outer free',0x300000-fa)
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