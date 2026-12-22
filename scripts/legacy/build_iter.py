import subprocess, re, os, sys
M='/home/g12233/mu-silicium-miro'
inc=M+'/Platforms/Xiaomi/miroPkg/Include/DXE.inc'
def build():
    env=dict(os.environ); env.update(FD_BASE='0xa7100000', FD_SIZE='0x300000', FD_BLOCKS='0x300')
    r=subprocess.run(['python3','build_uefi.py','-d','miro','-r','RELEASE','-c','-m','0'],cwd=M,env=env,capture_output=True,text=True,timeout=600)
    open('/mnt/g/ios26/uefi_build_iter.log','w').write(r.stdout+r.stderr)
    return r.returncode, r.stdout+r.stderr
for attempt in range(6):
    rc,out=build()
    print('attempt',attempt,'rc',rc)
    if rc==0: print('BUILD_OK'); break
    m=re.search(r'the (\d+)(?:th|st|nd|rd) file and (\d+)(?:th|st|nd|rd) file have the same file GUID\.\s*\n([0-9a-fA-F-]{36})',out)
    if not m:
        print('NO_GUID_MATCH'); break
    g=m.group(3).lower()
    print('duplicate guid',g)
    lines=open(inc,errors='replace').read().split(chr(10))
    keep=[l for l in lines if not (l.startswith('INF Binaries/miro/FactoryDxe/') and g in open(os.path.join(M,'Binaries/miro/FactoryDxe')+'/'+l.split('/')[3]+'/'+l.split('/')[3]+'.inf',errors='replace').read().lower())]
    if len(keep)==len(lines): print('cannot drop'); break
    open(inc,'w').write(chr(10).join(keep))
    print('dropped lines',len(lines)-len(keep))