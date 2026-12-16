import json, struct, bisect
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel'
m=json.load(open(K+'/kernel.map.json'))
print('keys',list(m.keys())[:10])
for k,v in m.items():
    if isinstance(v,(dict,list)): print(k,type(v),len(v))