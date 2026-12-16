import zipfile, plistlib, json
p='/mnt/i/MacShare/ios26-tools/iPhone18,2_26.6.2_23G90_Restore.ipsw'
z=zipfile.ZipFile(p)
names=[n for n in z.namelist() if 'BuildManifest' in n]
print('manifest members',names[:5])
data=z.read('BuildManifest.plist')
print('manifest bytes',len(data))
d=plistlib.loads(data)
ident=d['BuildIdentities'][0]
print('product', ident.get('Info',{}).get('ProductType'), 'build', ident.get('Info',{}).get('BuildNumber'))
for k,v in ident['Manifest'].items():
    path=(v.get('Info') or {}).get('Path','')
    if path and ('dmg' in path or 'kernelcache' in path.lower() or 'DeviceTree' in path):
        print(k,'->',path)

dev=[n for n in z.namelist() if n.startswith('Firmware/all_flash/DeviceTree')]
print('device trees',dev[:5])
kern=[n for n in z.namelist() if 'kernelcache' in n.lower()][:5]
print('kernelcache members',kern)