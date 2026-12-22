import json, subprocess, re
from pathlib import Path
T=Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree')
rec=json.loads((T/'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/osfmk/DEVELOPMENT/prng_random.o.json').read_text().strip().rstrip(','))
src=T/'.cache/xnu-work/bsd/kern/source_pthread_bootstrap.c'
args=[]; i=0; a=rec['arguments']
while i<len(a):
    v=a[i]
    if v==rec['file']: args.append(str(src))
    elif v=='-o': args.extend(['-o','/tmp/spb_test.o']); i+=1
    else: args.append(v)
    i+=1
r=subprocess.run(args,cwd=rec['directory'],capture_output=True,text=True)
err=r.stderr
lines2=err.splitlines()
for idx,l in enumerate(lines2):
    if 'error:' in l or 'fatal error' in l or 'error generated' in l:
        print('---',idx); print('\n'.join(lines2[max(0,idx-6):idx+4]))