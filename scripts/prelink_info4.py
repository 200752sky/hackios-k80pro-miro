import plistlib
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel/kernel.macho'
d=open(K,'rb').read()
start=0x51ec000
end=d.find(b'</plist>', start)
blob=d[start:end+len(b'</plist>')]
print('plist bytes', len(blob))
info=plistlib.loads(blob)
items=info.get('_PrelinkInfoDictionary') if isinstance(info,dict) else info
print('items', type(items), len(items) if items is not None else None)
for e in items or []:
    if isinstance(e,dict) and e.get('AppleSecurityExtension'):
        print('SECEXT', e.get('CFBundleIdentifier'))