import subprocess, pathlib
T=pathlib.Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work')
ai=T/'osfmk/arm/arm_init.c'; dh=T/'osfmk/mach/dyld_kernel_fixups.h'
a=ai.read_text(); h=dh.read_text(); a0=a; h0=h
assert 'miro_rt_w0' in a and 'miro_rt_w0' in h
# arm_init: add volatile counters + print
a=a.replace('unsigned long long miro_rt_w0;', 'unsigned long long miro_rt_w0;\nvolatile unsigned long miro_dbgb_pages, miro_dbgb_sites;\nvolatile int miro_dbgb_seg, miro_dbgb_page, miro_dbg_stop;',1)
a=a.replace('W0=%llx PS=%llx PC=%llx",', 'W0=%llx PS=%llx PC=%llx VP=%lu VS=%lu VSEG=%d VPAGE=%d STOP=%d",',1)
a=a.replace('miro_rt_w0, miro_rt_ps, miro_rt_pc);', 'miro_rt_w0, miro_rt_ps, miro_rt_pc,\n\t    (unsigned long)miro_dbgb_pages, (unsigned long)miro_dbgb_sites, miro_dbgb_seg, miro_dbgb_page, miro_dbg_stop);',1)
# volatile slot reads
a=a.replace('miro_slot_before0 = (unsigned long long)__static_ifinit_slots[0];', 'miro_slot_before0 = *(volatile unsigned long long*)&__static_ifinit_slots[0];',1)
a=a.replace('miro_slot_before1 = (unsigned long long)__static_ifinit_slots[1];', 'miro_slot_before1 = *(volatile unsigned long long*)&__static_ifinit_slots[1];',1)
# walk_chain counters
anchor='\tint                        stop = 0;'
assert anchor in h
h=h.replace(anchor, anchor+'\n\t{ extern volatile unsigned long miro_dbgb_pages; extern volatile int miro_dbgb_page; miro_dbgb_pages++; miro_dbgb_page = (int)pageIndex; }',1)
look='\t\t\tif (stop) {\n\t\t\t\tbreak;\n\t\t\t}'
if look not in h:
    look='\t\t\tint* stop) {'
print('site counter anchor found?', 'chainEnd' in h)
# add site counter where chain word loaded
look2='\t\t\tif (segInfo->pointer_format == DYLD_CHAINED_PTR_64_KERNEL_CACHE)'
print('alt', h.count('fixup_value'))
pathlib.Path('/tmp/ai7_base.c').write_text(a0); pathlib.Path('/tmp/ai7_new.c').write_text(a)
pathlib.Path('/tmp/dh7_base.h').write_text(h0); pathlib.Path('/tmp/dh7_new.h').write_text(h)
p1=subprocess.run(['diff','-u','--label','a/osfmk/arm/arm_init.c','--label','b/osfmk/arm/arm_init.c','/tmp/ai7_base.c','/tmp/ai7_new.c'],capture_output=True,text=True).stdout
p2=subprocess.run(['diff','-u','--label','a/osfmk/mach/dyld_kernel_fixups.h','--label','b/osfmk/mach/dyld_kernel_fixups.h','/tmp/dh7_base.h','/tmp/dh7_new.h'],capture_output=True,text=True).stdout
print('arm hunk lines',len(p1.splitlines()),'dyld',len(p2.splitlines()))
print(p1[:800])
print(p2[:1200])