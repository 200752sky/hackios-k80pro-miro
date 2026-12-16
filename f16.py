import json, struct, bisect
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel'
rep=json.load(open(K+'/kernel.json'))
print('stub_sites',len(rep.get('stub_sites',[])))
caller=0xfffffff009f84d90
sites=[(int(s,16),int(t,16)) for s,t in rep.get('stub_sites',[])]
near=sorted(sites,key=lambda x:abs(x[0]-caller))[:8]
for s,t in near: print('site',hex(s),'dist',hex(abs(s-caller)),'target',hex(t))