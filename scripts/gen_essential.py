import os, shutil
M='/home/g12233/mu-silicium-miro'
OUT=M+'/Binaries/miro/FactoryDxe'
inc=M+'/Platforms/Xiaomi/miroPkg/Include/DXE.inc'
base=inc+'.before-factory2'
orig=open(base, errors='replace').read()
sel=[]
for n in sorted(os.listdir(OUT)):
    l=n.lower()
    if ('display' in l) or ('usb' in l) or ('xhci' in l) or ('gop' in l):
        inf=os.path.join(OUT,n,n+'.inf')
        if os.path.exists(inf): sel.append('INF Binaries/miro/FactoryDxe/'+n+'/'+n+'.inf')
open(inc,'w').write(orig + chr(10) + '# essential factory drivers' + chr(10) + chr(10).join(sel) + chr(10))
print('essential infs', len(sel))
print(chr(10).join(sel)[:800])