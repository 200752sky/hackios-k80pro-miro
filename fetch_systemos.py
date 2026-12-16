#!/usr/bin/env python3
import hashlib, json, plistlib, sys, time, zipfile
from pathlib import Path
sys.path.insert(0, '/home/g12233/UniXNU-main/scripts')
from unixnu.ipsw import RangeFile
URL='https://updates.cdn-apple.com/2026SpringFCS/fullrestores/140-25976/000BB0A6-045B-47FF-AE4E-D8BF722E24FD/iPad17,1,iPad17,2,iPad17,3,iPad17,4_26.5.2_23F84_Restore.ipsw'
OUT=Path('/home/g12233/UniXNU-main/out/ipsw/23F84'); OUT.mkdir(parents=True, exist_ok=True)
MEMBER='094-54821-109.dmg.aea'; CHUNK=8<<20
class RF(RangeFile):
    def _block(self, index):
        last=None
        for attempt in range(10):
            try: return super()._block(index)
            except Exception as e:
                last=e; time.sleep(min(30,2**attempt))
        raise last
def sha256_file(p):
    h=hashlib.sha256()
    with open(p,'rb') as f:
        for c in iter(lambda: f.read(1<<24), b''): h.update(c)
    return h.hexdigest()
rf=RF(URL); zf=zipfile.ZipFile(rf); info=zf.getinfo(MEMBER)
dest=OUT/MEMBER; total=info.file_size
if dest.exists() and dest.stat().st_size==total:
    print('already complete'); sys.exit(0)
partial=dest.with_suffix(dest.suffix+'.partial')
done=partial.stat().st_size if partial.exists() else 0
print(f'{MEMBER}: {done}/{total}', flush=True)
with zf.open(info) as src, partial.open('r+b' if done else 'wb') as out:
    if done: out.seek(done); src.seek(done)
    while True:
        pos=out.tell()
        try: chunk=src.read(CHUNK)
        except Exception as e:
            print('restart', pos, e, flush=True); time.sleep(5); src.seek(pos); continue
        if not chunk: break
        out.write(chunk); out.flush()
if partial.stat().st_size!=total: sys.exit(f'incomplete {partial.stat().st_size}/{total}')
partial.rename(dest)
origin={'component':'Cryptex1,SystemOS','member':MEMBER,'size':total,'sha256':sha256_file(dest),'source':'remote'}
dest.with_suffix(dest.suffix+'.json').write_text(json.dumps(origin,indent=2)+'\n')
print('done', origin['sha256'], flush=True)