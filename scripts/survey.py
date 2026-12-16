import os
G='/mnt/g/ios26'
print('=== k90-boot dir ===')
for root,dirs,files in os.walk(G+'/k90-boot'):
    depth=root[len(G):].count('/')
    if depth>3: continue
    for f in sorted(files)[:40]:
        p=os.path.join(root,f)
        print(f'{os.path.getsize(p):>10} {p}')
print()
print('=== scripts mentioning ESP/mkfs/vfat ===')
import re
for f in sorted(os.listdir(G)):
    if not f.endswith(('.py','.sh')): continue
    try: s=open(os.path.join(G,f),errors='replace').read()
    except: continue
    if re.search(r'mkfs\.vfat|mtools|mcopy|ESP|esp\.img|BOOTAA64', s):
        print(' ', f, len(s))
