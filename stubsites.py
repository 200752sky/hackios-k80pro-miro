import json
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel'
rep=json.load(open(K+'/kernel.json'))
sites=rep.get('stub_sites')
print('stub_sites',len(sites) if sites else None)
caller=0xfffffff00a6f94c4
near=[]
if sites:
    for s,t in sites:
        sa=int(s,16)
        near.append((abs(sa-caller),s,t))
    near.sort()
    for d,s,t in near[:15]: print('dist',hex(d),'site',s,'target',t)
print('corecrypto stubbed targets:');
for a,c in sorted(rep['stubbed'].get('com.apple.kec.corecrypto',{}).items()): print(' ',a,c)