import os, shutil
M='/home/g12233/mu-silicium-miro'
P=M+'/Platforms/Xiaomi/miroPkg'
FACT='/mnt/g/ios26/device/miro_uefi_drivers'
inc=P+'/Include/DXE.inc'
if not os.path.exists(inc+'.before-factory'): shutil.copy(inc, inc+'.before-factory')
lines=[]; missing=[]
for f in sorted(os.listdir(FACT)):
    if '__' not in f or not f.endswith('.efi'): continue
    n=f[:-4].split('__')[0]
    inf=M+'/Binaries/miro/'+n+'/'+n+'.inf'
    if os.path.exists(inf): lines.append('INF Binaries/miro/'+n+'/'+n+'.inf')
    else:
        inf2=M+'/Binaries/miro/'+n+'.inf'
        if os.path.exists(inf2): lines.append('INF Binaries/miro/'+n+'.inf')
        else: missing.append(n)
open(inc,'w').write('# factory drivers from miro uefi_a'+chr(10)+chr(10).join(lines)+chr(10))
print('written', len(lines), 'missing', len(missing))
print('missing sample', missing[:10])