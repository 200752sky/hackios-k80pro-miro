import subprocess, pathlib
T=pathlib.Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work')
ai=T/'osfmk/arm/arm_init.c'; dh=T/'osfmk/mach/dyld_kernel_fixups.h'
a=ai.read_text(); h=dh.read_text(); a0=a; h0=h
# arm_init print extras + volatile slot reads + globals
a=a.replace('unsigned long long miro_rt_w0;', 'unsigned long long miro_rt_w0;\nvolatile unsigned long miro_dbgb_pages, miro_dbgb_sites;\nvolatile int miro_dbgb_seg, miro_dbgb_page, miro_dbg_stop;',1)
a=a.replace('W0=%llx PS=%llx PC=%llx",', 'W0=%llx PS=%llx PC=%llx VP=%lu VS=%lu VSEG=%d VPAGE=%d STOP=%d",',1)
a=a.replace('miro_rt_w0, miro_rt_ps, miro_rt_pc);', 'miro_rt_w0, miro_rt_ps, miro_rt_pc,\n\t    (unsigned long)miro_dbgb_pages, (unsigned long)miro_dbgb_sites, miro_dbgb_seg, miro_dbgb_page, miro_dbg_stop);',1)
a=a.replace('miro_slot_before0 = (unsigned long long)__static_ifinit_slots[0];', 'miro_slot_before0 = *(volatile unsigned long long*)&__static_ifinit_slots[0];',1)
a=a.replace('miro_slot_before1 = (unsigned long long)__static_ifinit_slots[1];', 'miro_slot_before1 = *(volatile unsigned long long*)&__static_ifinit_slots[1];',1)
# walk_chain: volatile page + site counter
anchor='\tint                        stop = 0;'
assert anchor in h
h=h.replace(anchor, anchor+'\n\t{ extern volatile unsigned long miro_dbgb_pages; extern volatile int miro_dbgb_page; miro_dbgb_pages++; miro_dbgb_page = (int)pageIndex; }',1)
siteanchor='\t\tfixup_value(chain, segInfo, slide, basePointers, &stop);'
assert siteanchor in h
h=h.replace(siteanchor, siteanchor+'\n\t\t{ extern volatile unsigned long miro_dbgb_sites; miro_dbgb_sites++; }',1)
# kernel_collection_slide: volatile seg + stop flag
seganchor='\t\t{ extern int miro_dbg_seg; miro_dbg_seg = (int)segIndex; }'
assert seganchor in h
h=h.replace(seganchor, seganchor+'\n\t\t{ extern volatile int miro_dbgb_seg; miro_dbgb_seg = (int)segIndex; }',1)
retanchor='\treturn stopped;\n}\n\n/*\n * Utility functions to adjust the load command vmaddrs'
assert retanchor in h, 'ret anchor'
h=h.replace(retanchor, '\t{ extern volatile int miro_dbg_stop; miro_dbg_stop = stopped; }\n'+retanchor,1)
pathlib.Path('/tmp/ai7_base.c').write_text(a0); pathlib.Path('/tmp/ai7_new.c').write_text(a)
pathlib.Path('/tmp/dh7_base.h').write_text(h0); pathlib.Path('/tmp/dh7_new.h').write_text(h)
p1=subprocess.run(['diff','-u','--label','a/osfmk/arm/arm_init.c','--label','b/osfmk/arm/arm_init.c','/tmp/ai7_base.c','/tmp/ai7_new.c'],capture_output=True,text=True).stdout
p2=subprocess.run(['diff','-u','--label','a/osfmk/mach/dyld_kernel_fixups.h','--label','b/osfmk/mach/dyld_kernel_fixups.h','/tmp/dh7_base.h','/tmp/dh7_new.h'],capture_output=True,text=True).stdout
patch=p1+p2
open('/tmp/miro-fixup-diag7.patch','w').write(patch)
print('patch7 bytes',len(patch))
print(p2[-1500:])