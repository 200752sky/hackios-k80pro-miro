import json
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel'
rep=json.load(open(K+'/kernel.json'))
slide=int(rep['collection_slide'],0)
print('slide',hex(slide))
st=rep['stubbed']
print('owners',len(st))
for owner,targets in st.items():
    if 'corecrypto' in owner:
        print(owner, len(targets))
        for a,c in sorted(targets.items()): print(' ',a,c,'raw',hex(int(a,16)-slide))