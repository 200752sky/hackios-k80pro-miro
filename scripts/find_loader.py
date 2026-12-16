import os, re
ROOT='/home/g12233/mu-silicium-miro'
hits=[]
for root,dirs,files in os.walk(ROOT):
    dirs[:]=[x for x in dirs if x not in ('Build','.git','openssl','Mu_Basecore')]
    for f in files:
        if not f.endswith(('.inf','.dsc','.dsc.inc','.fdf','.fdf.inc','.dec','.c','.h','.aslc')): continue
        p=os.path.join(root,f)
        try: s=open(p,errors='replace').read()
        except: continue
        if '9B665204-A133-47A2-9396-9E2B370A4E25' in s.upper() or 'unixnu.toml' in s:
            hits.append(p)
print('files referencing loader name/GUID:')
for h in sorted(set(hits)): print('  ',h)
print()
# find any dir named UniXNU
for root,dirs,files in os.walk(ROOT):
    dirs[:]=[x for x in dirs if x not in ('Build','.git','openssl','Mu_Basecore')]
    for dd in list(dirs):
        if 'unixnu' in dd.lower():
            print('DIR', os.path.join(root,dd)); 
