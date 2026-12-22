import subprocess, pathlib
T=pathlib.Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work')
ai=T/'osfmk/arm/arm_init.c'
a=ai.read_text(); a0=a
assert 'miro_dbg_raw' in a and 'miro_kc_slide_ret' in a, 'diag patches not applied'
a=a.replace('int miro_dbg_level;\n', 'int miro_dbg_level;\nunsigned long long miro_slot_before0;\nunsigned long long miro_slot_before1;\n',1)
anchor='\tk_mh = &_mh_execute_header;'
assert a.count(anchor)==1, a.count(anchor)
a=a.replace(anchor, '\tmiro_slot_before0 = (unsigned long long)__static_ifinit_slots[0];\n\tmiro_slot_before1 = (unsigned long long)__static_ifinit_slots[1];\n'+anchor,1)
a=a.replace('level=%d",', 'level=%d before0=%016llx before1=%016llx",',1)
a=a.replace('\t    miro_dbg_raw, miro_dbg_loc, miro_dbg_level);', '\t    miro_dbg_raw, miro_dbg_loc, miro_dbg_level,\n\t    miro_slot_before0, miro_slot_before1);',1)
pathlib.Path('/tmp/ai4_base.c').write_text(a0); pathlib.Path('/tmp/ai4_new.c').write_text(a)
p=subprocess.run(['diff','-u','--label','a/osfmk/arm/arm_init.c','--label','b/osfmk/arm/arm_init.c','/tmp/ai4_base.c','/tmp/ai4_new.c'],capture_output=True,text=True).stdout
open('/tmp/miro-fixup-diag4.patch','w').write(p)
print('patch4 bytes',len(p)); print(p[:900])