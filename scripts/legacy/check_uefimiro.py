import os, hashlib, time
R='/home/g12233/uefi-miro'
print('exists', os.path.isdir(R))
for sub in ['','Build']:
    p=os.path.join(R,sub)
    if os.path.isdir(p): print('DIR',p, sorted(os.listdir(p))[:20])
fd='/home/g12233/uefi-miro/Build/miroPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd'
if os.path.exists(fd):
    d=open(fd,'rb').read()
    print('FD', len(d), hashlib.sha256(d).hexdigest()[:16], time.ctime(os.path.getmtime(fd)))
else:
    print('no FD at', fd)
for root,dirs,files in os.walk('/home/g12233/uefi-miro'):
    dirs[:]=[x for x in dirs if x not in ('.git','openssl')]
    for f in files:
        if f.endswith('.fd') and 'FV' in root:
            p=os.path.join(root,f); print('  fd:', p, os.path.getsize(p), time.ctime(os.path.getmtime(p)))
