#!/usr/bin/env python3
"""boot26-fixed.img surgery: rebuild boot26.img UEFI FD with miro original DXE drivers,
miro DisplayDxe, 1440x3200 panel XML and MiroProgressDxe; keep BootShim/ESP/DTB."""
import struct, lzma, os, re, gzip

G='/mnt/g/ios26'
M='/home/g12233/mu-silicium-miro'
MIRO_DRV=G+'/device/miro_uefi_drivers'

def guid_str(b):
    return (f'{int.from_bytes(b[0:4],"little"):08X}-{int.from_bytes(b[4:6],"little"):04X}-'
            f'{int.from_bytes(b[6:8],"little"):04X}-' + b[8:10].hex().upper() + '-' + b[10:16].hex().upper())
def ffs_guid(b):
    return guid_str(b[0:16])

def parse_fv(fv):
    sig = fv.find(b'_FVH', 32, 64)
    assert sig >= 0, 'no FVH'
    hdrlen = struct.unpack_from('<H', fv, sig+8)[0]
    fvlen  = struct.unpack_from('<Q', fv, sig-8)[0]
    off = hdrlen
    files = []
    while off + 24 <= fvlen:
        size = struct.unpack_from('<I', fv, off+20)[0] & 0xFFFFFF
        ftype = fv[off+18]
        if ftype == 0xFF or size == 0:
            break
        files.append({'off': off, 'size': size, 'type': ftype, 'guid': ffs_guid(fv[off:off+24]),
                      'hdr': bytes(fv[off:off+24]), 'raw': bytes(fv[off:off+size])})
        off += (size + 7) & ~7
    return {'hdrlen': hdrlen, 'fvlen': fvlen, 'files': files, 'free_start': off}

def sections_of(ffs_raw, size):
    p = 24; out = []
    while p + 4 <= size:
        s = struct.unpack_from('<I', ffs_raw, p)[0]
        ssize = s & 0xFFFFFF; stype = (s >> 24) & 0xFF
        if ssize < 4 or p + ssize > size: break
        out.append({'off': p, 'size': ssize, 'type': stype, 'data_off': p+4, 'data_len': ssize-4})
        p += (ssize + 3) & ~3
    return out

def ui_name(ffs_raw, size):
    for s in sections_of(ffs_raw, size):
        if s['type'] == 0x15:
            data = ffs_raw[s['data_off']:s['data_off']+s['data_len']]
            try:
                return data.decode('utf-16-le').split(chr(0))[0]
            except Exception:
                return None
    return None

def fv_from_fd(fd):
    """return (outer_fv_bytes, inner_fv_bytes, outer_info)"""
    info = parse_fv(fd)
    # find GUID-defined LZMA section in file with type 0x0B
    for f in info['files']:
        if f['type'] != 0x0B: continue
        secs = sections_of(f['raw'], f['size'])
        for s in secs:
            if s['type'] != 0x02: continue
            base = s['off']
            guid = f['raw'][base+4:base+20]
            dataoff = struct.unpack_from('<H', f['raw'], base+20)[0]
            payload = f['raw'][base+dataoff : s['off']+s['size']]
            inner = lzma.decompress(payload)
            return info, inner, guid, dataoff
    raise RuntimeError('no compressed FV image section')

def lzma_compress_edk2(data):
    filt = [{'id': lzma.FILTER_LZMA1, 'dict_size': 1<<24, 'lc': 3, 'lp': 0, 'pb': 2,
             'mode': lzma.MODE_NORMAL, 'nice_len': 128, 'mf': lzma.MF_BT4, 'depth': 0}]
    return lzma.compress(data, format=lzma.FORMAT_ALONE, filters=filt)

def build_ffs(guid_bytes, ftype, secs):
    """secs: list of (type, bytes)"""
    body = b''
    for stype, data in secs:
        total = 4 + len(data)
        hdr = struct.pack('<I', (total & 0xFFFFFF) | (stype << 24))
        body += hdr + data
        if len(body) % 4: body += b'\x00' * (4 - len(body) % 4)
    size = 24 + len(body)
    hdr = bytearray(guid_bytes + b'\x00\x00' + bytes([ftype, 0x00]) + struct.pack('<I', size)[:3] + b'\xF8')
    # checksums: header = 0xAA + sum(header bytes) mod 256 ; file = 0xAA + sum(body) mod 256
    hsum = (0xAA + sum(hdr)) & 0xFF
    fsum = (0xAA + sum(body)) & 0xFF
    hdr[16] = hsum; hdr[17] = fsum
    return bytes(hdr) + body

def ffs_ui_section(name):
    return (0x15, name.encode('utf-16-le') + b'\x00\x00')

print('=== load boot26 pieces')
blob = open(G+'/stub/boot26_blob.bin','rb').read()
shim = blob[:0xb0]
fd26 = blob[0xb0:0xb0+0x300000]
esp  = blob[0x3000b0:0x3000b0+327680*512]
print('shim', len(shim), 'fd', len(fd26), 'esp', len(esp))
info26, inner26, lz_guid, lz_dataoff = fv_from_fd(fd26)
print('outer files', len(info26['files']), 'free_start', hex(info26['free_start']))
i26 = parse_fv(inner26)
print('inner fvlen', hex(i26['fvlen']), 'files', len(i26['files']), 'free_start', hex(i26['free_start']), 'free bytes', hex(i26['fvlen']-i26['free_start']))

print('=== load our miro build FD to source DisplayDxe + progress driver + panel xml')
fd_m = open(M+'/Build/miroPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd','rb').read()
info_m, inner_m, _, _ = fv_from_fd(fd_m)
im = parse_fv(inner_m)
miro_ffs = {}
for f in im['files']:
    miro_ffs.setdefault(f['guid'], f)
names = {g: ui_name(f['raw'], f['size']) for g, f in miro_ffs.items()}
print('miro build inner files', len(im['files']))
for target, guid in [('DisplayDxe','4138022F-06C7-4F79-9C94-7E33B511A4E7'),
                     ('MiroProgressDxe','6A3C1F42-9B7E-4C1D-8E55-2C0B9D4A7F22')]:
    print(target, 'in miro build:', guid in miro_ffs, names.get(guid))

print('=== miro original driver set')
miro_pe = {}; miro_depex = {}
for fn in os.listdir(MIRO_DRV):
    if fn.endswith('.efi'):
        g = fn[:-4].split('__')[-1].upper(); miro_pe[g] = open(MIRO_DRV+'/'+fn,'rb').read()
    elif fn.endswith('.depex'):
        g = fn[:-6].upper(); miro_depex[g] = open(MIRO_DRV+'/'+fn,'rb').read()
print('miro pe', len(miro_pe), 'depex', len(miro_depex))

print('=== patch inner FV: replace driver PE32 in place')
EXCLUDE_GUIDS = set()  # keep BDS / DXE core of the original image
for f in i26['files']:
    nm = ui_name(f['raw'], f['size']) or ''
    if 'BdsDxe' in nm or 'DxeCore' in nm or 'UniXNU' in nm:
        EXCLUDE_GUIDS.add(f['guid'])
print('excluded guids', EXCLUDE_GUIDS)
replaced = []; bigger = []; unmatched = 0
for f in i26['files']:
    g = f['guid']
    if g in EXCLUDE_GUIDS or g not in miro_pe:
        unmatched += 1; continue
    secs = sections_of(f['raw'], f['size'])
    pe_sec = next((s for s in secs if s['type'] == 0x10), None)
    if not pe_sec:
        bigger.append((g, 'no-pe32')); continue
    new = miro_pe[g]
    if len(new) > pe_sec['data_len']:
        bigger.append((g, len(new), pe_sec['data_len'])); continue
    base = f['off'] + pe_sec['data_off']
    inner26[base:base+len(new)] = new
    inner26[base+len(new):base+pe_sec['data_len']] = b'\x00' * (pe_sec['data_len'] - len(new))
    replaced.append(g)
print('replaced', len(replaced), 'skipped-bigger/missing', len(bigger), 'unmatched', unmatched)
for b in bigger[:10]: print('  skip', b)

print('=== add DisplayDxe / MiroProgressDxe / panel XML into inner FV free space')
free_start = i26['free_start']; fvlen = i26['fvlen']
cursor = free_start
def append_ffs(raw, label):
    global cursor
    cursor = (cursor + 7) & ~7
    if cursor + len(raw) > fvlen:
        raise RuntimeError(f'no space for {label}')
    inner26[cursor:cursor+len(raw)] = raw
    cursor += len(raw)
    print(f'  added {label} at 0x{cursor-len(raw):x} size {len(raw)}')
# DisplayDxe and MiroProgressDxe from our build
for guid in ('4138022F-06C7-4F79-9C94-7E33B511A4E7', '6A3C1F42-9B7E-4C1D-8E55-2C0B9D4A7F22'):
    src = miro_ffs.get(guid)
    if src is None:
        print('  missing from build:', guid); continue
    append_ffs(src['raw'], f'ffs {names.get(guid) or guid}')
# panel XML raw files with the exact names the miro DisplayDxe looks for
xml = open(G+'/device/miro-panel-120hz.xml','rb').read()
for nm in ('o11u_42_02_0b_dsc_cmd.xml', 'o11u_42_02_0a_dsc_cmd.xml', 'p11_42_0d_0a_dsc_cmd.xml'):
    body = xml
    if nm.startswith('o11u_42_02_0a'):
        body = xml.replace(b'<PanelName>miro-o11u-120hz</PanelName>', b'<PanelName>o11u_42_02_0a</PanelName>')
    elif nm.startswith('o11u_42_02_0b'):
        body = xml.replace(b'<PanelName>miro-o11u-120hz</PanelName>', b'<PanelName>o11u_42_02_0b</PanelName>')
    guid = os.urandom(16)
    raw = build_ffs(guid, 0x02, [ffs_ui_section(nm), (0x19, body)])
    append_ffs(raw, f'panel xml {nm}')
# fill remaining free space with 0xFF
if cursor < fvlen:
    inner26[cursor:fvlen] = b'\xff' * (fvlen - cursor)

print('=== rebuild outer FV')
new_inner = bytes(inner26)
new_lz = lzma_compress_edk2(new_inner)
print('new lzma size', len(new_lz), 'orig', 0x12401a)
assert lzma.decompress(new_lz) == new_inner, 'lzma roundtrip failed'
# rebuild file1 section
f1_hdr = info26['files'][1]['hdr']
guid16 = f1_hdr[0:16]
sec = struct.pack('<I', ((0x18 + len(new_lz)) & 0xFFFFFF) | (0x02 << 24)) + lz_guid + struct.pack('<HH', 0x18, 0x1) + new_lz
ffs_body = sec
ffs_size = 24 + len(ffs_body)
hdr = bytearray(guid16 + b'\x00\x00' + bytes([0x0B, 0x00]) + struct.pack('<I', ffs_size)[:3] + b'\xF8')
hdr[16] = (0xAA + sum(hdr)) & 0xFF
hdr[17] = (0xAA + sum(ffs_body)) & 0xFF
file1 = bytes(hdr) + ffs_body
# outer FV: file0 unchanged, file1 replaces at same offset 0xe000
outer = bytearray(fd26)
outer[0x48:0x48+info26['files'][0]['size']] = info26['files'][0]['raw']
outer[0xe000:0xe000+len(file1)] = file1
free_after = 0xe000 + len(file1)
if free_after > 0x300000:
    raise RuntimeError('outer FV overflow')
outer[free_after:0x300000] = b'\xff' * (0x300000 - free_after)
new_fd = bytes(outer)
print('new fd size', len(new_fd), 'free after', hex(0x300000-free_after))

print('=== verify new FD parse')
try:
    import uefi_firmware
    fw = uefi_firmware.AutoParser(new_fd).parse()
    cnt = [0]
    def walk(o):
        d = getattr(o, 'data', None)
        if isinstance(d, (bytes, bytearray)) and d[:2] == b'MZ': cnt[0] += 1
        for c in getattr(o,'objects',[]) or []: walk(c)
    walk(fw)
    print('PE32 in new FD:', cnt[0])
except Exception as e:
    print('verify failed:', e)

print('=== rebuild boot26-fixed.img')
new_blob = shim + new_fd + esp
print('new blob size', len(new_blob))
new_gz = gzip.compress(new_blob, 9)
print('new gzip size', len(new_gz), 'orig gz 28151516')
orig = open(G+'/boot26.img','rb').read()
dtb = orig[28155612:28155612+3104]
assert dtb[:4] == b'\xd0\x0d\xfe\xed'
kernel = new_gz + dtb
hdr_block = bytearray(orig[:4096])
struct.pack_into('<I', hdr_block, 8, len(kernel))
out = bytes(hdr_block) + kernel
pad = (-len(out)) % 4096
out += b'\x00' * pad
open(G+'/boot26-fixed.img','wb').write(out)
print('boot26-fixed.img written', len(out))