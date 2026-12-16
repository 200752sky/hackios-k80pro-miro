import json
from pathlib import Path
T=Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree')
rec=json.loads((T/'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/osfmk/DEVELOPMENT/prng_random.o.json').read_text().strip().rstrip(','))
args=rec['arguments']
print('nargs',len(args))
defs=[a for a in args if a.startswith('-D') or a.startswith('-U')]
print('defines',defs[:60])
print('includes',[a for a in args if a.startswith('-I')][:20])
print('target',[a for a in args if a.startswith('--target') or a.startswith('-target')])