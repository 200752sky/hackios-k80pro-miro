import uuid, pathlib
fd=pathlib.Path('/home/g12233/mu-silicium-miro/Build/miroPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd')
d=fd.read_bytes()
print('size', len(d), 'sha256', __import__('hashlib').sha256(d).hexdigest()[:16])
def guid_bytes(g):
    u=uuid.UUID(g)
    return u.bytes_le
guids={'DisplayDxe':'4138022F-06C7-4F79-9C94-7E33B511A4E7','UsbConfigDxe':'CD823A4D-7DEC-4531-AE5D-4134FA4127B8','MiroProgressDxe':None}
for name,g in guids.items():
    if g is None: continue
    print(name, 'present' if guid_bytes(g) in d else 'MISSING')