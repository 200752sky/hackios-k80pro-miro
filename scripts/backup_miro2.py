import shutil, os, hashlib
src='/home/g12233/mu/Mu-Silicium-main/Build/miro2Pkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd'
dst='/mnt/g/ios26/work/miro2_fd_good_56709176.fd'
if not os.path.exists(dst): shutil.copy(src,dst)
d=open(dst,'rb').read()
print('backup', dst, len(d), hashlib.sha256(d).hexdigest()[:16])
