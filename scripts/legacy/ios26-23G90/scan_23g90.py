import hashlib, json, struct
from pathlib import Path
OUT = Path('/mnt/g/ios26/ios26-23G90'); OUT.mkdir(parents=True, exist_ok=True)
def uuid_candidates(window):
    out = []
    for off in range(0, len(window)-16, 4):
        b = window[off:off+16]
        if b[6] >> 4 == 4 and (b[8] & 0xC0) == 0x80 and any(b):
            out.append(('%s-%s-%s-%s-%s' % (b[0:4].hex(), b[4:6].hex(), b[6:8].hex(), b[8:10].hex(), b[10:16].hex()), off))
    return out
def scan(path):
    h = hashlib.sha256(); found = []
    with open(path,'rb') as f:
        bs = struct.unpack_from('<I', f.read(4096), 36)[0]; f.seek(0)
        buf = b''; base = 0; CH = 1 << 26
        while True:
            chunk = f.read(CH)
            if not chunk: break
            h.update(chunk)
            data = buf + chunk
            pos = 0
            while True:
                i = data.find(b'APSB', pos)
                if i < 0: break
                pos = i + 4
                blk = base + i - 32
                if blk < 0 or blk % bs: continue
                win = data[i-32:i-32+1024]
                for u, off in uuid_candidates(win):
                    found.append({'uuid': u, 'off': off, 'block': blk})
            buf = data[-64:]; base += len(data) - 64
    return h.hexdigest(), found
result = {}
for name in ('os','systemos','appos'):
    p = Path(f'/mnt/i/MacShare/ios26-tools/out/ipsw/v57/26/{name}.dmg')
    if not p.exists(): continue
    sha, found = scan(p)
    # dedupe uuids
    uu = {}
    for f in found: uu.setdefault(f['uuid'], []).append(f)
    result[name] = {'size': p.stat().st_size, 'sha256': sha, 'uuids': {k: v[:3] for k,v in uu.items()}}
    print(name, p.stat().st_size, sha[:16], list(uu)[:5], flush=True)
(OUT/'meta2.json').write_text(json.dumps(result, indent=1))
print('done')