import json
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel'
m=json.load(open(K+'/kernel.map.json'))
want={0xfffffff007c73a30:'_memset',0xfffffff007c737d0:'_memmove',0xfffffff0073486c0:'_lck_mtx_lock',0xfffffff007aa2684:'_IOLog',0xfffffff007c5e850:'_panic'}
for key,v in m['functions'].items():
    nv=int(v['native'],16)
    if nv in want: print(want[nv],'old',key,'how',v.get('how'))
print('--- data section matches')
for key,v in m['data'].items():
    nv=int(v['native'],16)
    if nv in want: print(want[nv],'old',key,'how',v.get('how'))