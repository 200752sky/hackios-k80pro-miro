import json
from pathlib import Path
T=Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree')
rec=json.loads((T/'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/osfmk/DEVELOPMENT/prng_random.o.json').read_text().strip().rstrip(','))
args=rec['arguments']
out=[]
i=0
while i<len(args):
    if args[i] in ('-D','-U') and i+1<len(args):
        out.append(args[i]+args[i+1]); i+=2; continue
    i+=1
print('n',len(out))
for d in out: print(d)