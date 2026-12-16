#!/usr/bin/env python3
"""boot26-fixed.img surgery v2: with correct FV base detection (inner FV may start after an
8-byte section prefix inside the LZMA payload)."""
import struct, lzma, os, re, gzip

G='/mnt/g/ios26'
M='/home/g12233/mu-silicium-miro'
MIRO_DRV=G+'/device/miro_uefi_drivers'

def guid_str(b):
    return (f'{int.from_bytes(b[0:4],"little"):08X}-{int.from_bytes(b[4:6],"little"):04X}-'
            f'{int.from_bytes(b[6:8],"little"):04X}-' + b[8:10].hex().upper() + '-' + b[10:16].hex().upper())

def detect_fv(data):
    """find an FV header in data; return (base, fvlen, hdrlen)"""
    for sig in [m.start() for m in re.finditer(b'_FVH', data[:4096])]:
        fvlen = struct.unpack_from('<Q', data, sig-8)[0]
        hdrlen = struct.unpack_from('<H', data, sig+8)[0]
        if 0x30 <= hdrlen <= 0x200 and 0 < fvlen <= len(data):
            return sig-32, fvlen, hdrlen
    return None

def parse_fv(fv, base=0, fvlen=None, hdrlen=None):
    info = {'base': base}
    sig = fv.find(b'_FVH', base+32, base+64)
    if hdrlen is None: hdrlen = struct.unpack_from('<H', fv, sig+8)[0]
    if fvlen is None: fvlen = struct.unpack_from('<Q', fv, sig-8)[0]
    info.update({'hdrlen': hdrlen, 'fvlen': fvlen, 'hdrlen_abs': base+hdrlen, 'fvlen_abs': fvlen})
    off = base + hdrlen; files = []
    end = base + fvlen
    while off + 24 <= end:
        size = struct.unpack_from('<I', fv, off+20)[0] & 0xFFFFFF
        ftype = fv[off+18]
        if ftype == 0xFF or size == 0: break
        files.append({'off': off, 'size': size, 'type': ftype,
                      'guid': guid_str(fv[off:off+16]), 'raw': bytes(fv[off:off+size])})
        off += (size + 7) & ~7
    info['files'] = files; info['free_start'] = off
    return info

def sections_of(raw, size):
    p = 24; out = []
    while p + 4 <= size:
        s = struct.unpack_from('<I', raw, p)[0]
        ssize = s & 0xFFFFFF; stype = (s >> 24) & 0xFF
        if ssize < 4 or p + ssize > size: break
        out.append({'off': p, 'size': ssize, 'type': stype, 'data_off': p+4, 'data_len': ssize-4})
        p += (ssize + 3) & ~3
    return out

def ui_name(raw, size):
    for s in sections_of(raw, size):
        if s['type'] == 0x15:
            try: return raw[s['data_off']:s['data_off']+s['data_len']].decode('utf-16-le').split(chr(0))[0]
            except Exception: return None
    return None

def fd_parts(fd):
    """returns (outer_info, inner_full, fv_base, fvlen, lz_guid, dataoff)"""
    outer = parse_fv(fd)
    for f in outer['files']:
        if f['type'] != 0x0B: continue
        for s in sections_of(f['raw'], f['size']):
            if s['type'] != 0x02: continue
            base = f['off'] + s['off']
            guid = fd[base+4:base+20]
            dataoff = struct.unpack_from('<H', fd, base+20)[0]
            payload = fd[base+dataoff : f['off']+s['off']+s['size']]
            inner = lzma.decompress(payload)
            det = detect_fv(inner)
            assert det, 'no FV in decompressed payload'
            b, fvlen, hdrlen = det
            return outer, bytearray(inner), b, fvlen, hdrlen, guid, dataoff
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

print('=== load boot26 pieces')
blob = open(G+'/stub/boot26_blob.bin','rb').read()
shim = blob[:0xb0]
fd26 = blob[0xb0:0xb0+0x300000]
esp  = blob[0x3000b0:0x3000b0+327680*512]
o26, inner26, base26, fvlen26, hdrlen26, lz_guid, dataoff = fd_parts(fd26)
print(f'outer files {len(o26["files"])}, inner FV base={base26} fvlen=0x{fvlen26:x} hdrlen=0x{hdrlen26:x}')
i26 = parse_fv(inner26, base26, fvlen26, hdrlen26)
print('inner files', len(i26['files']), 'free_start', hex(i26['free_start']), 'free bytes', hex(base26+fvlen26-i26['free_start']))

print('=== load our miro build FD (source of DisplayDxe / progress driver)')
fd_m = open(M+'/Build/miroPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd','rb').read()
om, inner_m, basem, fvlenm, hdrlenm, _, _ = fd_parts(fd_m)
im = parse_fv(inner_m, basem, fvlenm, hdrlenm)
miro_ffs = {}; miro_names = {}
for f in im['files']:
    miro_ffs.setdefault(f['guid'], f); miro_names[f['guid']] = ui_name(f['raw'], f['size'])
print('miro build inner files', len(im['files']))

print('=== miro original driver binaries')
miro_pe = {}
for fn in os.listdir(MIRO_DRV):
    if fn.endswith('.efi'):
        g = fn[:-4].split('__')[-1].upper()
        miro_pe[g] = open(MIRO_DRV+'/'+fn,'rb').read()
print('miro pe', len(miro_pe))

print('=== replace matching PE32 in place')
replaced, bigger, unmatched = [], [], 0
EXCLUDE_NAMES = ('BdsDxe', 'DxeCore', 'UniXNU', 'UniXnu', 'unixnu')
for f in i26['files']:
    nm = ui_name(f['raw'], f['size']) or ''
    if any(x in nm for x in EXCLUDE_NAMES):
        continue
    g = f['guid']
    if g not in miro_pe:
        unmatched += 1; continue
    secs = sections_of(f['raw'], f['size'])
    pe_sec = next((s for s in secs if s['type'] == 0x10), None)
    if not pe_sec:
        bigger.append((nm, g, 'no-pe32')); continue
    new = miro_pe[g]
    if len(new) > pe_sec['data_len']:
        bigger.append((nm, g, len(new), pe_sec['data_len'])); continue
    p = f['off'] + pe_sec['data_off']
    inner26[p:p+len(new)] = new
    inner26[p+len(new):p+pe_sec['data_len']] = b'\x00' * (pe_sec['data_len'] - len(new))
    replaced.append(nm or g)
print('replaced', len(replaced), 'skipped', len(bigger), 'unmatched', unmatched)
for r in replaced[:20]: print('  repl:', r)
for b in bigger[:15]: print('  skip:', b)

print('=== append new FFS files (DisplayDxe, progress, panel xml)')
cursor = i26['free_start']
end = base26 + fvlen26
added = []
def append_ffs(raw, label):
    global cursor
    cursor = (cursor + 7) & ~7
    if cursor + len(raw) > end: raise RuntimeError('no space: '+label)
    inner26[cursor:cursor+len(raw)] = raw
    cursor += len(raw); added.append(label)
    print(f'  added {label} @0x{cursor-len(raw):x} size={len(raw)}')
for guid, label in [('4138022F-06C7-4F79-9C94-7E33B511A4E7', 'DisplayDxe'),
                    ('6A3C1F42-9B7E-4C1D-8E55-2C0B9D4A7F22', 'MiroProgressDxe')]:
    src = miro_ffs.get(guid)
    if src is None:
        print('  MISSING from miro build:', label); continue
    append_ffs(src['raw'], label + ' (' + (miro_names.get(guid) or '') + ')')
xml = open(G+'/device/miro-panel-120hz.xml','rb').read()
for nm, panel in (('o11u_42_02_0b_dsc_cmd.xml','o11u_42_02_0b'), ('o11u_42_02_0a_dsc_cmd.xml','o11u_42_02_0a')):
    body = xml
    if b'<PanelName>miro-o11u-120hz</PanelName>' in body:
        body = body.replace(b'<PanelName>miro-o11u-120hz</PanelName>', ('<PanelName>%s</PanelName>' % panel).encode())
    raw = build_ffs(os.urandom(16), 0x02, [ui_sec(nm), (0x19, body)])
    append_ffs(raw, 'panel '+nm)
if cursor < end: inner26[cursor:end] = b'\xff' * (end - cursor)

print('=== recompress and rebuild outer FV')
new_inner = bytes(inner26)
new_lz = lzma_compress_edk2(new_inner)
print('new lzma', len(new_lz), 'old', len(open(G+'/inner_fv.lzma','rb').read()))
assert lzma.decompress(new_lz) == new_inner
sec_size = 0x18 + len(new_lz)
sec = struct.pack('<I', (sec_size & 0xFFFFFF) | (0x02 << 24)) + lz_guid + struct.pack('<HH', 0x18, 0x1) + new_lz
ffs_size = 24 + len(sec)
hdr = bytearray(b'\x00'*24)
f1hdr = o26['files'][1]['raw'][:24]
hdr = bytearray(f1hdr[:16] + b'\x00\x00' + bytes([0x0B, 0x00]) + struct.pack('<I', ffs_size)[:3] + b'\xF8')
hdr[16] = (0xAA + sum(hdr)) & 0xFF
hdr[17] = (0xAA + sum(sec)) & 0xFF
file1 = bytes(hdr) + sec
outer = bytearray(fd26)
f0 = o26['files'][0]
outer[0x48:0x48+f0['size']] = f0['raw']
new_f1_off = f0['off'] + ((f0['size'] + 7) & ~7)
new_f1_off = max(new_f1_off, 0xe000)
outer[new_f1_off:new_f1_off+len(file1)] = file1
free_after = new_f1_off + len(file1)
if free_after > 0x300000: raise RuntimeError('outer FV overflow')
outer[free_after:0x300000] = b'\xff' * (0x300000 - free_after)
new_fd = bytes(outer)
print('new fd', len(new_fd), 'free after', hex(0x300000-free_after))
open(G+'/boot26_fixed_fd.bin','wb').write(new_fd)

print('=== verify new FD')
import uefi_firmware
fw = uefi_firmware.AutoParser(new_fd).parse()
cnt = [0]; gset = set()
def walk(o):
    d = getattr(o, 'data', None)
    if isinstance(d, (bytes, bytearray)) and d[:2] == b'MZ': cnt[0] += 1
    for c in getattr(o, 'objects', []) or []: walk(c)
walk(fw)
print('PE32 in new FD:', cnt[0])

print('=== rebuild boot image')
new_blob = shim + new_fd + esp
new_gz = gzip.compress(new_blob, 9)
orig = open(G+'/boot26.img','rb').read()
dtb = orig[28155612:28155612+3104]
assert dtb[:4] == b'\xd0\x0d\xfe\xed'
kernel = new_gz + dtb
hdr_block = bytearray(orig[:4096])
struct.pack_into('<I', hdr_block, 8, len(kernel))
out = bytes(hdr_block) + kernel
out += b'\x00' * ((-len(out)) % 4096)
open(G+'/boot26-fixed.img','wb').write(out)
print('boot26-fixed.img', len(out), 'sha256 written')
print('DONE')