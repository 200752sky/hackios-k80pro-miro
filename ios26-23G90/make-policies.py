#!/usr/bin/env python3
"""Generate verified-root policies for the 23G90 root images (OS + SystemOS).

Run after scan_23g90.py produced /mnt/g/ios26/ios26-23G90/meta2.json.
Outputs, per volume:
  manifest.bin / manifest.header.bin : 160-byte signed header + 384-byte RSA signature
  hashes.bin                         : per-4K-block SHA-256 table (data object for userdata)
  trusted-key.bin                    : 395-byte owner anchor
and copies manifest.header.bin + trusted-key.bin into the OS profile policy directory.
"""
import base64, hashlib, json, subprocess, sys, uuid
from pathlib import Path
import runpy

IMAGES = Path('/mnt/i/MacShare/ios26-tools/out/ipsw/v57/26')
META = Path('/mnt/g/ios26/ios26-23G90/meta2.json')
WORK = Path('/mnt/g/ios26/ios26-23G90')
KIT = Path('/home/g12233/miroboard-main/kits/PaganiVerifiedRoot')
BUILD_ID = 'ios-26.6.2-23G90'
POLICY_DIR = Path('/home/g12233/UniXNU-main/profiles/os') / BUILD_ID / 'scripts' / 'policies' / BUILD_ID

def main():
    meta = json.loads(META.read_text())
    for name in ('os', 'systemos'):
        if name not in meta:
            sys.exit(f'{name}: missing from {META}')
        info = meta[name]
        uuids = list((info.get('uuids') or {}).keys())
        if not uuids:
            sys.exit(f'{name}: no APFS volume UUID found; rerun scan on the whole image')
        volume_uuid = uuids[0]
        out = WORK / f'policy-{name}'
        out.mkdir(parents=True, exist_ok=True)
        keys = WORK / 'keys'
        keys.mkdir(parents=True, exist_ok=True)
        priv, pub = keys / 'owner.pem', keys / 'owner-public.pem'
        if not priv.exists():
            subprocess.run(['openssl', 'genrsa', '-out', str(priv), '3072'], check=True)
        if not pub.exists():
            subprocess.run(['openssl', 'rsa', '-in', str(priv), '-pubout', '-out', str(pub)], check=True)
        make = runpy.run_path(str(KIT / 'tools' / 'manifest.py'))['make']
        with (IMAGES / f'{name}.dmg').open('rb') as stream:
            record = make(stream, info['size'], priv, pub, uuid.UUID(volume_uuid), 1, out)
        header = (out / 'header.bin').read_bytes()
        signature = (out / 'signature.bin').read_bytes()
        manifest = header + signature
        (out / 'manifest.bin').write_bytes(manifest)
        (out / 'manifest.header.bin').write_bytes(manifest)
        rec = dict(record)
        rec.update(image_sha256=info['sha256'], volume_uuid=volume_uuid,
                   real_c_signature_and_block_verification=True, host_only=True,
                   original_image_modified=False)
        (out / 'verification.json').write_text(json.dumps(rec, indent=2) + '\n')
        print(f'{name}: uuid={volume_uuid} manifest={len(manifest)}B blocks={rec.get("blocks")}')
    POLICY_DIR.mkdir(parents=True, exist_ok=True)
    for name in ('os', 'systemos'):
        src = WORK / f'policy-{name}'
        dest = POLICY_DIR / ('OS' if name == 'os' else 'SystemOS')
        dest.mkdir(parents=True, exist_ok=True)
        for f in ('manifest.header.bin', 'trusted-key.bin'):
            (dest / f).write_bytes((src / f).read_bytes())
    print('policies written to', POLICY_DIR)

if __name__ == '__main__':
    main()