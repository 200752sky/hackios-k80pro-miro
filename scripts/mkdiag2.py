import subprocess, pathlib
T=pathlib.Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work')
ai=T/'osfmk/arm/arm_init.c'; dh=T/'osfmk/mach/dyld_kernel_fixups.h'
a=ai.read_text(); h=dh.read_text()
a0=a; h0=h
# arm_init globals
a=a.replace('int miro_kc_slide_ret;\n', 'int miro_kc_slide_ret;\nint miro_dbg_seg = -1;\nint miro_dbg_page = -1;\nint miro_dbg_reason = 0;\n',1)
# extend panic format
old_fmt='panic("miro-fixup-diag: fileset=%d slide_ret=%d slot0=%016llx slot1=%016llx",'
new_fmt='panic("miro-fixup-diag: fileset=%d slide_ret=%d slot0=%016llx slot1=%016llx dbg_seg=%d dbg_page=%d dbg_reason=%d",'
assert old_fmt in a
a=a.replace(old_fmt,new_fmt,1)
old_args='''\t    miro_fileset_path, miro_kc_slide_ret,
\t    (unsigned long long)__static_ifinit_slots[0],
\t    (unsigned long long)__static_ifinit_slots[1]);'''
new_args='''\t    miro_fileset_path, miro_kc_slide_ret,
\t    (unsigned long long)__static_ifinit_slots[0],
\t    (unsigned long long)__static_ifinit_slots[1],
\t    miro_dbg_seg, miro_dbg_page, miro_dbg_reason);'''
assert old_args in a
a=a.replace(old_args,new_args,1)
# dyld header edits
anchor='\tint                       chainEnd = 0;'
assert anchor in h
h=h.replace(anchor, anchor+'\n\t{ extern int miro_dbg_page; miro_dbg_page = (int)pageIndex; }',1)
# walk_chain default stop
old1='\t\t\tdefault:\n\t\t\t\tdyldLogFunc("unknown pointer format 0x%04X", segInfo->pointer_format);\n\t\t\t\tstop = 1;'
if old1 not in h:
    # fallback: insert before specific stop in walk_chain default
    old1='dyldLogFunc("unknown pointer format 0x%04X", segInfo->pointer_format);'
assert old1 in h
h=h.replace(old1, old1+'\n\t\t\t\t{ extern int miro_dbg_reason; miro_dbg_reason = 1; }',1)
# fixup_value invalid cache level
old2='dyldLogFunc("Invalid cache level: %d\\n", fixupLoc->fixup64.cacheLevel);'
assert old2 in h, 'cachelevel log missing'
h=h.replace(old2, old2+'\n\t\t\t{ extern int miro_dbg_reason; miro_dbg_reason = 2; }',1)
# kernel_collection_slide MULTI
old3='\t\t\tif (offsetInPage & DYLD_CHAINED_PTR_START_MULTI) {\n\t\t\t\t// FIXME: Implement this\n\t\t\t\treturn 1;'
assert old3 in h, 'multi block missing'
new3='\t\t\tif (offsetInPage & DYLD_CHAINED_PTR_START_MULTI) {\n\t\t\t\t{ extern int miro_dbg_seg, miro_dbg_page, miro_dbg_reason;\n\t\t\t\t  miro_dbg_seg = (int)segIndex; miro_dbg_page = (int)pageIndex; miro_dbg_reason = 3; }\n\t\t\t\t// FIXME: Implement this\n\t\t\t\treturn 1;'
h=h.replace(old3,new3,1)
# set seg per segment
old4='\t\tif (fixupStarts->seg_info_offset[segIndex] == 0) {\n\t\t\tcontinue;\n\t\t}'
assert old4 in h
h=h.replace(old4, old4+'\n\t\t{ extern int miro_dbg_seg; miro_dbg_seg = (int)segIndex; }',1)
pathlib.Path('/tmp/ai_base.c').write_text(a0); pathlib.Path('/tmp/ai_new.c').write_text(a)
pathlib.Path('/tmp/dh_base.h').write_text(h0); pathlib.Path('/tmp/dh_new.h').write_text(h)
p1=subprocess.run(['diff','-u','--label','a/osfmk/arm/arm_init.c','--label','b/osfmk/arm/arm_init.c','/tmp/ai_base.c','/tmp/ai_new.c'],capture_output=True,text=True).stdout
p2=subprocess.run(['diff','-u','--label','a/osfmk/mach/dyld_kernel_fixups.h','--label','b/osfmk/mach/dyld_kernel_fixups.h','/tmp/dh_base.h','/tmp/dh_new.h'],capture_output=True,text=True).stdout
patch=p1+p2
open('/tmp/miro-fixup-diag2.patch','w').write(patch)
print('patch bytes',len(patch))
print(p1[:600])
print(p2[:800])