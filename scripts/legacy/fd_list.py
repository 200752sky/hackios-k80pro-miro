import os, uuid
fd=open('/home/g12233/mu-silicium-miro/Build/miroPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd','rb').read()
d='/mnt/g/ios26/device/miro_uefi_drivers'
names={}
for f in os.listdir(d):
    if '__' in f and f.endswith('.efi'):
        n,g=f[:-4].split('__'); names[uuid.UUID(g).bytes_le]=n
present=[names[k] for k in names if k in fd]
print('factory drivers in FD:', len(present))
print('sample:', present[:15])