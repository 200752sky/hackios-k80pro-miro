#!/usr/bin/env python3
import os, re, shutil
M = '/home/g12233/mu-silicium-miro'
DODGE = M + '/Binaries/dodge'; MIRO = M + '/Binaries/miro'
EXT = '/mnt/g/ios26/device/miro_uefi_drivers'
# extracted by GUID
pe = {f[:-4]: open(EXT + '/' + f, 'rb').read() for f in os.listdir(EXT) if f.endswith('.efi')}
dex = {f[:-6]: open(EXT + '/' + f, 'rb').read() for f in os.listdir(EXT) if f.endswith('.depex')}
if os.path.exists(MIRO): shutil.rmtree(MIRO)
shutil.copytree(DODGE, MIRO)
replaced_e, replaced_d, missing = 0, 0, []
for root, dirs, files in os.walk(DODGE):
    for f in files:
        if not f.endswith('.inf'): continue
        p = os.path.join(root, f)
        s = open(p, encoding='utf-8', errors='replace').read()
        gm = re.search(r'FILE_GUID\s*=\s*([0-9A-Fa-f-]{36})', s)
        if not gm: continue
        g = gm.group(1).upper()
        rel = os.path.relpath(root, DODGE)
        dst = os.path.join(MIRO, rel)
        if g in pe:
            efis = [x for x in os.listdir(dst) if x.endswith('.efi')]
            for e in efis:
                open(os.path.join(dst, e), 'wb').write(pe[g]); replaced_e += 1
            if g in dex:
                deps = [x for x in os.listdir(dst) if x.endswith('.depex')]
                if deps:
                    for d in deps: open(os.path.join(dst, d), 'wb').write(dex[g])
                    replaced_d += 1
        else:
            missing.append((rel, g))
print('efi replaced', replaced_e, 'depex replaced', replaced_d, 'not-extracted drivers', len(missing))
for rel, g in missing[:10]: print('  keep dodge:', rel, g)