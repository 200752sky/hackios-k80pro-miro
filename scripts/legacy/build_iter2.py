import subprocess, re, os
M='/home/g12233/mu-silicium-miro'
inc=M+'/Platforms/Xiaomi/miroPkg/Include/DXE.inc'
F=M+'/Binaries/miro/FactoryDxe'
def build():
    env=dict(os.environ); env.update(FD_BASE='0xa7100000', FD_SIZE='0x300000', FD_BLOCKS='0x300')
    r=subprocess.run(['python3','build_uefi.py','-d','miro','-r','RELEASE','-c','-m','0'],cwd=M,env=env,capture_output=True,text=True,timeout=600)
    return r.returncode, r.stdout+r.stderr
for attempt in range(6):
    rc,out=build()
    print('attempt',attempt,'rc',rc)
    if rc==0: print('BUILD_OK'); break
    idx=out.find('have the same file GUID')
    if idx<0: print('no marker'); break
    tail=out[idx:idx+200]
    m=re.search(r'([0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12})', tail)
    if not m: print('no guid'); break
    g=m.group(1).lower(); print('dup',g)
    lines=open(inc,errors='replace').read().split(chr(10))
    keep=[]; dropped=0
    for l in lines:
        if l.startswith('INF Binaries/miro/FactoryDxe/'):
            name=l.split('/')[3]
            inf=os.path.join(F,name,name+'.inf')
            if os.path.exists(inf) and g in open(inf,errors='replace').read().lower():
                dropped+=1; continue
        keep.append(l)
    print('dropped',dropped)
    if dropped==0: break
    open(inc,'w').write(chr(10).join(keep))