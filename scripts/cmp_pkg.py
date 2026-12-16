import difflib, os, hashlib
A='/home/g12233/mu-silicium-miro/Platforms/Xiaomi/miroPkg'
B='/home/g12233/uefi-miro/Platforms/Xiaomi/miroPkg'
for f in ['miro.fdf','miro.dsc','Include/APRIORI.inc','Include/RAW.inc','Include/DXE.inc']:
    pa=os.path.join(A,f); pb=os.path.join(B,f)
    if not os.path.exists(pb):
        print(f, 'MISSING in uefi-miro'); continue
    da=open(pa,errors='replace').read().splitlines()
    db=open(pb,errors='replace').read().splitlines()
    if da==db:
        print(f, 'IDENTICAL'); continue
    print('=====', f, 'DIFF (uefi-miro -> current) =====')
    for line in difflib.unified_diff(db, da, lineterm='', n=2):
        print(line)
