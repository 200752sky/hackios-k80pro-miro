import json, subprocess, os
from pathlib import Path
T=Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree')
rec=json.loads((T/'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/osfmk/DEVELOPMENT/prng_random.o.json').read_text().strip().rstrip(','))
src=T/'.cache/xnu-work/bsd/kern/source_pthread_bootstrap.c'
print('record file',rec.get('file'))
print('dir',rec.get('directory'))
args=[]
i=0
a=rec['arguments']
while i<len(a):
    v=a[i]
    if v==rec['file']:
        args.append(str(src))
    elif v=='-o':
        args.extend(['-o','/tmp/spb_test.o']); i+=1
    else: args.append(v)
    i+=1
print('cmd head',args[:6])
r=subprocess.run(args,cwd=rec['directory'],capture_output=True,text=True)
print('rc',r.returncode)
print('STDOUT',r.stdout[-3000:])
print('STDERR',r.stderr[-3000:])