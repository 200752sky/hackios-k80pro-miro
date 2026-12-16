import plistlib
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel/kernel.macho'
d=open(K,'rb').read()
blob=d[0x51ec000:0x51ec000+0x278000]
try:
    info=plistlib.loads(blob)
    print('root type', type(info))
    if isinstance(info, dict):
        print('keys', list(info.keys())[:6])
        items=info.get('_PrelinkInfoDictionary') or info.get('PrelinkInfoDictionary')
    else:
        items=info
    print('items', type(items), len(items) if items is not None else None)
    if items:
        for e in items:
            ident=e.get('CFBundleIdentifier','?') if isinstance(e,dict) else '?'
            if isinstance(e,dict) and e.get('AppleSecurityExtension'):
                print('SECEXT', ident)
except Exception as ex:
    print('err', ex)
    print(blob[:64])