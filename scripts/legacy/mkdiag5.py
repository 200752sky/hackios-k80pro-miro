import subprocess, pathlib
T=pathlib.Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work')
ai=T/'osfmk/arm/arm_init.c'; dh=T/'osfmk/mach/dyld_kernel_fixups.h'
a=ai.read_text(); h=dh.read_text(); a0=a; h0=h
assert 'miro_slot_before0' in a and 'miro_dbg_reason' in h
# arm_init globals
a=a.replace('unsigned long long miro_slot_before1;\n', 'unsigned long long miro_slot_before1;\nunsigned long long miro_rt_fixupstarts;\nunsigned long long miro_rt_seginfo2;\nunsigned long long miro_rt_segoff2;\nunsigned long long miro_rt_pagestart2;\nunsigned long long miro_kc_mh;\nunsigned long long miro_slide;\n',1)
# capture kc_mh and slide: after kc_mh assignment line in fileset branch
a=a.replace('\t\tkc_mh = (kernel_mach_header_t*)(VM_KERNEL_LINK_ADDRESS + slide);', '\t\tkc_mh = (kernel_mach_header_t*)(VM_KERNEL_LINK_ADDRESS + slide);\n\t\tmiro_kc_mh = (unsigned long long)(uintptr_t)kc_mh;\n\t\tmiro_slide = (unsigned long long)slide;',1)
# extend panic format & args
a=a.replace('before0=%016llx before1=%016llx",', 'before0=%016llx before1=%016llx\nK=%llx M=%llx FS=%llx SI2=%llx SO2=%llx PS2=%llx",',1)
a=a.replace('\t    miro_slot_before0, miro_slot_before1);', '\t    miro_slot_before0, miro_slot_before1,\n\t    miro_kc_mh, miro_slide, miro_rt_fixupstarts, miro_rt_seginfo2, miro_rt_segoff2, miro_rt_pagestart2);',1)
# dyld header: capture runtime fixup starts info
anchor='\tint stopped = 0;'
assert anchor in h
ins='''\t{ extern unsigned long long miro_rt_fixupstarts, miro_rt_seginfo2, miro_rt_segoff2, miro_rt_pagestart2;
\t  miro_rt_fixupstarts = (unsigned long long)(uintptr_t)fixupStarts;
\t  if (fixupStarts->seg_count > 2 && fixupStarts->seg_info_offset[2] != 0) {
\t\tconst struct dyld_chained_starts_in_segment *si2 = (const struct dyld_chained_starts_in_segment *)((uintptr_t)fixupStarts + fixupStarts->seg_info_offset[2]);
\t\tmiro_rt_seginfo2 = (unsigned long long)(uintptr_t)si2;
\t\tmiro_rt_segoff2 = (unsigned long long)si2->segment_offset;
\t\tmiro_rt_pagestart2 = (si2->page_count > 2) ? (unsigned long long)si2->page_start[2] : 0xFFFFULL;
\t  } }
'''
h=h.replace(anchor, ins+anchor,1)
pathlib.Path('/tmp/ai5_base.c').write_text(a0); pathlib.Path('/tmp/ai5_new.c').write_text(a)
pathlib.Path('/tmp/dh5_base.h').write_text(h0); pathlib.Path('/tmp/dh5_new.h').write_text(h)
p1=subprocess.run(['diff','-u','--label','a/osfmk/arm/arm_init.c','--label','b/osfmk/arm/arm_init.c','/tmp/ai5_base.c','/tmp/ai5_new.c'],capture_output=True,text=True).stdout
p2=subprocess.run(['diff','-u','--label','a/osfmk/mach/dyld_kernel_fixups.h','--label','b/osfmk/mach/dyld_kernel_fixups.h','/tmp/dh5_base.h','/tmp/dh5_new.h'],capture_output=True,text=True).stdout
patch=p1+p2
open('/tmp/miro-fixup-diag5.patch','w').write(patch)
print('patch5 bytes',len(patch))
print(patch[:1200])