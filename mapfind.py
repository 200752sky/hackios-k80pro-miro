import json, struct, bisect
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel'
m=json.load(open(K+'/kernel.map.json'))
fs=m['functions']
items=list(fs.items())[:5]
print('sample',items)
targets=['0xfffffe000a76ce30','0xa76ce30','0xfffffff00a76ce30','612190512']
for t in targets:
    if t in fs: print('FOUND',t,fs[t])
    else: print('miss',t)
print('inputs',m['inputs'])