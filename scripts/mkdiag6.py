import subprocess, pathlib
T=pathlib.Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work')
ai=T/'osfmk/arm/arm_init.c'; dh=T/'osfmk/mach/dyld_kernel_fixups.h'
a=ai.read_text(); h=dh.read_text(); a0=a; h0=h
assert 'miro_rt_pagestart2' in a and 'miro_rt_pagestart2' in h
a=a.replace('unsigned long long miro_slide;\n', 'unsigned long long miro_slide;\nunsigned long long miro_rt_w0;\nunsigned long long miro_rt_ps;\nunsigned long long miro_rt_pc;\n',1)
a=a.replace('PS2=%llx",', 'PS2=%llx W0=%llx PS=%llx PC=%llx",',1)
a=a.replace('miro_rt_segoff2, miro_rt_pagestart2);', 'miro_rt_segoff2, miro_rt_pagestart2,\n\t    miro_rt_w0, miro_rt_ps, miro_rt_pc);',1)
anchor='\t\tconst struct dyld_chained_starts_in_segment* segInfo = (const struct dyld_chained_starts_in_segment*)((uintptr_t)fixupStarts + fixupStarts->seg_info_offset[segIndex]);'
assert anchor in h
h=h.replace(anchor, anchor+'\n\t\t{ extern unsigned long long miro_rt_ps, miro_rt_pc; if (segIndex == 2) { miro_rt_ps = segInfo->page_size; miro_rt_pc = segInfo->page_count; } }',1)
look='\t\t\t} else {\n\t\t\t\t// one chain per page'
assert look in h, 'else anchor missing'
h=h.replace(look, '\t\t\t} else {\n\t\t\t\tif (segIndex == 2 && pageIndex == 2) { extern unsigned long long miro_rt_w0; miro_rt_w0 = *(volatile uint64_t*)((uintptr_t)mh + segInfo->segment_offset + (uintptr_t)pageIndex * segInfo->page_size + offsetInPage); }\n\t\t\t\t// one chain per page',1)
pathlib.Path('/tmp/ai6_base.c').write_text(a0); pathlib.Path('/tmp/ai6_new.c').write_text(a)
pathlib.Path('/tmp/dh6_base.h').write_text(h0); pathlib.Path('/tmp/dh6_new.h').write_text(h)
p1=subprocess.run(['diff','-u','--label','a/osfmk/arm/arm_init.c','--label','b/osfmk/arm/arm_init.c','/tmp/ai6_base.c','/tmp/ai6_new.c'],capture_output=True,text=True).stdout
p2=subprocess.run(['diff','-u','--label','a/osfmk/mach/dyld_kernel_fixups.h','--label','b/osfmk/mach/dyld_kernel_fixups.h','/tmp/dh6_base.h','/tmp/dh6_new.h'],capture_output=True,text=True).stdout
patch=p1+p2
open('/tmp/miro-fixup-diag6.patch','w').write(patch)
print('patch6 bytes',len(patch)); print(p2[:1600])