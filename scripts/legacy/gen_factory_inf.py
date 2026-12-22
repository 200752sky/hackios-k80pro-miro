import os, shutil, uuid
M='/home/g12233/mu-silicium-miro'
FACT='/mnt/g/ios26/device/miro_uefi_drivers'
OUT=M+'/Binaries/miro/FactoryDxe'
inc=M+'/Platforms/Xiaomi/miroPkg/Include/DXE.inc'
os.makedirs(OUT, exist_ok=True)
entries=[]
for f in sorted(os.listdir(FACT)):
    if '__' not in f or not f.endswith('.efi'): continue
    name, g = f[:-4].split('__', 1)
    d = os.path.join(OUT, name)
    os.makedirs(d, exist_ok=True)
    shutil.copy(os.path.join(FACT, f), os.path.join(d, name + '.efi'))
    inf = '[Defines]' + chr(10)
    inf += '  INF_VERSION                    = 0x00010005' + chr(10)
    inf += '  BASE_NAME                      = ' + name + chr(10)
    inf += '  FILE_GUID                      = ' + g + chr(10)
    inf += '  MODULE_TYPE                    = DXE_DRIVER' + chr(10)
    inf += '  VERSION_STRING                 = 1.0' + chr(10) + chr(10)
    inf += '[Binaries]' + chr(10)
    inf += '  PE32|' + name + '.efi|True' + chr(10) + chr(10)
    inf += '[Depex]' + chr(10) + '  TRUE' + chr(10)
    open(os.path.join(d, name + '.inf'), 'w').write(inf)
    entries.append('INF Binaries/miro/FactoryDxe/' + name + '/' + name + '.inf')
before = inc + '.before-factory2'
if not os.path.exists(before): shutil.copy(inc, before)
old = open(inc, errors='replace').read()
open(inc, 'w').write(old + chr(10) + '# factory DXE drivers from miro uefi_a' + chr(10) + chr(10).join(entries) + chr(10))
print('generated infs', len(entries))