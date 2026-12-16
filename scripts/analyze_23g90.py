import hashlib, json, struct, sys
from pathlib import Path
OUT = Path('/mnt/g/ios26/ios26-23G90'); OUT.mkdir(parents=True, exist_ok=True)
def uuids_in(path):
    found = []
    with open(path, 'rb') as f:
        data = f.read(1 << 28)
    pos = 0
    while True:
        i = data.find(b'APSB', pos)
        if i < 0: break
        blk = i - 32
        pos = i + 4
        if blk < 0 or blk % 4096: continue
        window = data[blk:blk+4096]
        for off in range(0, 4096-16, 4):
            b = window[off:off+16]
            if b[6] >> 4 == 4 and (b[8] & 0xC0) == 0x80 and any(b):
                u = '%s-%s-%s-%s-%s' % (b[0:4].hex(), b[4:6].hex(), b[6:8].hex(), b[8:10].hex(), b[10:16].hex())
                found.append((blk, off, u))
    return found[:20]
def sha256(path):
    h = hashlib.sha256()
    with open(path,'rb') as f:
        for chunk in iter(lambda: f.read(1<<24), b''): h.update(chunk)
    return h.hexdigest()
def nx_block_size(path):
    with open(path,'rb') as f:
        head = f.read(4096)
    return struct.unpack_from('<I', head, 36)[0]
result = {}
for name in ('os','systemos','appos'):
    p = Path(f'/mnt/i/MacShare/ios26-tools/out/ipsw/v57/26/{name}.dmg')
    if not p.exists(): continue
    result[name] = {'size': p.stat().st_size, 'sha256': sha256(p), 'apfs_candidates': uuids_in(p), 'block_size': nx_block_size(p)}
    print(name, result[name]['size'], result[name]['sha256'][:16], result[name]['apfs_candidates'][:3], flush=True)
(OUT/'meta.json').write_text(json.dumps(result, indent=1))
print('done')