import json, bisect
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel'
m=json.load(open(K+'/kernel.map.json'))
pairs=[]
for k,v in m['functions'].items():
    pairs.append((int(v['native'],16), v.get('name') or '?'))
pairs.sort(); addrs=[a for a,_ in pairs]
slide=0x3480000
for a in (0xfffffff00af22720,0xfffffff00a7af3a4,0xfffffff00aeabbdc,0xfffffff00aeac0a0,0xfffffff00af23734,0xfffffff00aead494,0xfffffff00aeaffb0,0xfffffff00aeae1a4,0xfffffff00af22c98,0xfffffff00b0f4960):
    nt=(a-slide)&0xFFFFFFFFFFFFFFFF
    i=bisect.bisect_right(addrs,nt)-1
    print(hex(a),'->',pairs[i][1]+'+'+hex(nt-pairs[i][0]) if i>=0 else '?')