import json, subprocess, os
W='/home/g12233/xnu-k90-first'
inputs=json.load(open('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/xnu-inputs.json'))
base={os.path.basename(p['path']): p['path'] for p in inputs['patches']}
conf=['bcm2837-machine-config.patch','native-pac-keys.patch','no-apple-cpu-counters.patch','native-arm-pan.patch','non-apple-iommu-bootstrap.patch']
for name in conf:
    path=base[name]
    r=subprocess.run(['git','apply','--3way',path],cwd=W,capture_output=True,text=True)
    print('===',name,'rc',r.returncode)
    if r.returncode!=0: print(r.stderr[-500:])
r=subprocess.run(['git','diff','--name-only','--diff-filter=U'],cwd=W,capture_output=True,text=True)
print('CONFLICTED FILES:')
print(r.stdout)