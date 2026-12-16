#!/usr/bin/env python3
"""Resumable extraction of the AEA disk images of the 23F84 IPSW, then AEA decrypt on Linux."""
import hashlib, json, plistlib, sys, time, urllib.request, zipfile
from pathlib import Path
sys.path.insert(0, '/home/g12233/UniXNU-main/scripts')
from unixnu.ipsw import RangeFile

URL = 'https://updates.cdn-apple.com/2026SpringFCS/fullrestores/140-25976/000BB0A6-045B-47FF-AE4E-D8BF722E24FD/iPad17,1,iPad17,2,iPad17,3,iPad17,4_26.5.2_23F84_Restore.ipsw'
OUT = Path('/home/g12233/UniXNU-main/out/ipsw/23F84')
CHUNK = 8 << 20

class RobustRangeFile(RangeFile):
    def _block(self, index):
        last = None
        for attempt in range(10):
            try:
                return super()._block(index)
            except Exception as error:  # IncompleteRead, reset connections, ...
                last = error
                time.sleep(min(30, 2 ** attempt))
        raise last

def sha256_file(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for chunk in iter(lambda: f.read(1 << 24), b''):
            h.update(chunk)
    return h.hexdigest()

def extract_member(zf, member, destination):
    info = zf.getinfo(member)
    total = info.file_size
    partial = destination.with_suffix(destination.suffix + '.partial')
    done = partial.stat().st_size if partial.exists() else 0
    if done > total:
        partial.unlink()
        done = 0
    print(f'{member}: {done}/{total}', flush=True)
    with zf.open(info) as source, partial.open('r+b' if done else 'wb') as target:
        if done:
            target.seek(done)
            source.seek(done)
        while True:
            position = target.tell()
            try:
                chunk = source.read(CHUNK)
            except Exception as error:
                print(f'restart at {position}: {error}', flush=True)
                time.sleep(5)
                source.seek(position)
                continue
            if not chunk:
                break
            target.write(chunk)
            target.flush()
    if partial.stat().st_size != total:
        raise SystemExit(f'{member}: incomplete {partial.stat().st_size}/{total}')
    partial.rename(destination)
    digest = sha256_file(destination)
    origin = {
        'component': 'OS' if 'OS' in member else member,
        'member': member,
        'size': total,
        'sha256': digest,
        'source': 'remote',
    }
    destination.with_suffix(destination.suffix + '.json').write_text(json.dumps(origin, indent=2) + '\n')
    print(f'{member}: done sha256={digest}', flush=True)
    return destination

def main():
    rf = RobustRangeFile(URL)
    zf = zipfile.ZipFile(rf)
    bm = plistlib.loads(zf.read('BuildManifest.plist'))
    ident = None
    for item in bm['BuildIdentities']:
        info = item['Info']
        if (info.get('DeviceClass') == 'j820ap' and info.get('RestoreBehavior') == 'Erase'
                and int(item['ApBoardID'], 16) == 12):
            ident = item
            break
    if ident is None:
        raise SystemExit('no matching build identity')
    members = [ident['Manifest'][comp]['Info']['Path'] for comp in ('OS', 'Cryptex1,SystemOS')]
    print('members', members, flush=True)
    OUT.mkdir(parents=True, exist_ok=True)
    for member in members:
        destination = OUT / Path(member).name
        if destination.exists() and destination.stat().st_size == zf.getinfo(member).file_size:
            print(member, 'already complete', flush=True)
            continue
        extract_member(zf, member, destination)

if __name__ == '__main__':
    main()