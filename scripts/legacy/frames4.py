import json, bisect
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel'
m=json.load(open(K+'/kernel.map.json'))
funcs={int(k,16):v for k,v in m['functions'].items()}
natives=sorted((int(v['native'],16), v.get('name') or '?') for v in funcs.values())
addrs=[a for a,_ in natives]
slide=0x3480000
for name,pc in (('F01',0xfffffff00a7ae2cc),('F02',0xfffffff00b0df08c),('F03',0xfffffff00b0ed828),('F06',0xfffffff00aeae098)):
    nt=(pc-slide)&0xFFFFFFFFFFFFFFFF
    i=bisect.bisect_right(addrs,nt)-1
    print(name, hex(nt), natives[i][1] if i>=0 else '?', '+', hex(nt-natives[i][0]) if i>=0 else '')