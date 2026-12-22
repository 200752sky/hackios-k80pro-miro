import os, hashlib, time
for base in ['/home/g12233/mu/Mu-Silicium-main/Build/miroPkg/RELEASE_CLANGPDB/FV',
             '/home/g12233/mu/Mu-Silicium-main/Build/miro2Pkg/RELEASE_CLANGPDB/FV',
             '/home/g12233/mu/Mu-Silicium-main/Build/miroPkg/DEBUG_CLANGPDB/FV']:
    fd=os.path.join(base,'SILICIUM_UEFI.fd')
    if os.path.exists(fd):
        d=open(fd,'rb').read()
        print(f'{fd}\n   len {len(d)} sha {hashlib.sha256(d).hexdigest()[:16]} mtime {time.ctime(os.path.getmtime(fd))}')
    else: print('missing', fd)
# also the boot images built from it?
for p in ['/home/g12233/mu/Mu-Silicium-main']:
    for f in os.listdir(p):
        print('  top:', f)
