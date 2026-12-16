import struct, json
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel'
rep=json.load(open(K+'/kernel.json'))
print('inputs keys', list(rep['inputs'].keys()) if isinstance(rep['inputs'],dict) else type(rep['inputs']))
print(json.dumps(rep['inputs'], indent=1)[:800])
print('closure type', type(rep['closure']), len(rep['closure']) if hasattr(rep['closure'],'__len__') else '')
if isinstance(rep['closure'],dict): print('closure sample', list(rep['closure'].items())[:3])
elif isinstance(rep['closure'],list): print('closure sample', rep['closure'][:5])