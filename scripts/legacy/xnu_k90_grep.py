import os, re
ROOT='/home/g12233/xnu-k90-first'
pats={'rdimage':0,'RAMDisk':0,'rootdev':0,'"md0"':0,'ramdisk-size':0}
hits={k:[] for k in pats}
exts=('.c','.h','.cpp','.hpp','.iig','.y','.l')
count=0
for root,dirs,files in os.walk(ROOT):
    dirs[:]=[d for d in dirs if d not in ('.git','BUILD','build','obj')]
    for f in files:
        if not f.endswith(exts): continue
        p=os.path.join(root,f)
        try: s=open(p,errors='replace').read()
        except: continue
        count+=1
        for k in pats:
            if k.strip('"') in s:
                hits[k].append(p)
print('scanned', count, 'files')
for k,v in hits.items():
    print(f'--- {k}: {len(v)} files')
    for p in v[:6]: print('   ', p.replace(ROOT,''))
