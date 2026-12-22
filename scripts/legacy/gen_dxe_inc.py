import os, shutil, subprocess, uuid
M='/home/g12233/mu-silicium-miro'
P=M+'/Platforms/Xiaomi/miroPkg'
FACT='/mnt/g/ios26/device/miro_uefi_drivers'
inc=P+'/Include/DXE.inc'
orig=open(inc, errors='replace').read()
shutil.copy(inc, inc+'.before-factory')
lines=[]
names=sorted(f for f in os.listdir(FACT) if '__' in f and f.endswith('.efi'))
missing=0
for f in names:
    n=f[:-4].split('__')[0]
    real=M+'/Binaries/miro/'+n
    if not os.path.isdir(real) and not os.path.exists(real+'.inf'):
        missing+=1; continue
    lines.append('INF Binaries/miro/'+n+'/'+n+'.inf' if os.path.isdir(real) else 'INF Binaries/miro/'+n)
open(inc,'w').write('# factory drivers from miro uefi_a
'+chr(10).join(lines)+chr(10))
print('factory infs written', len(lines), 'missing inf dir', missing, 'of', len(names))