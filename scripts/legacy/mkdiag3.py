import subprocess, pathlib
T=pathlib.Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work')
ai=T/'osfmk/arm/arm_init.c'; dh=T/'osfmk/mach/dyld_kernel_fixups.h'
a=ai.read_text(); h=dh.read_text(); a0=a; h0=h
assert 'miro_dbg_reason' in a and 'miro_dbg_reason = 2' in h, 'diag2 not applied?'
# arm_init: add raw/loc/level globals + extend format
a=a.replace('int miro_dbg_reason = 0;\n', 'int miro_dbg_reason = 0;\nunsigned long long miro_dbg_raw;\nunsigned long long miro_dbg_loc;\nint miro_dbg_level;\n',1)
a=a.replace('dbg_seg=%d dbg_page=%d dbg_reason=%d",', 'dbg_seg=%d dbg_page=%d dbg_reason=%d raw=%016llx loc=%016llx level=%d",',1)
a=a.replace('\t    miro_dbg_seg, miro_dbg_page, miro_dbg_reason);', '\t    miro_dbg_seg, miro_dbg_page, miro_dbg_reason,\n\t    miro_dbg_raw, miro_dbg_loc, miro_dbg_level);',1)
# dyld header: record on invalid cache level
h=h.replace('{ extern int miro_dbg_reason; miro_dbg_reason = 2; }', '{ extern int miro_dbg_reason; miro_dbg_reason = 2;\n\t\t\t  extern unsigned long long miro_dbg_raw, miro_dbg_loc; extern int miro_dbg_level;\n\t\t\t  miro_dbg_raw = fixupLoc->raw64; miro_dbg_loc = (unsigned long long)(uintptr_t)fixupLoc; miro_dbg_level = fixupLoc->fixup64.cacheLevel; }',1)
pathlib.Path('/tmp/ai3_base.c').write_text(a0); pathlib.Path('/tmp/ai3_new.c').write_text(a)
pathlib.Path('/tmp/dh3_base.h').write_text(h0); pathlib.Path('/tmp/dh3_new.h').write_text(h)
p1=subprocess.run(['diff','-u','--label','a/osfmk/arm/arm_init.c','--label','b/osfmk/arm/arm_init.c','/tmp/ai3_base.c','/tmp/ai3_new.c'],capture_output=True,text=True).stdout
p2=subprocess.run(['diff','-u','--label','a/osfmk/mach/dyld_kernel_fixups.h','--label','b/osfmk/mach/dyld_kernel_fixups.h','/tmp/dh3_base.h','/tmp/dh3_new.h'],capture_output=True,text=True).stdout
patch=p1+p2
open('/tmp/miro-fixup-diag3.patch','w').write(patch)
print('patch3 bytes',len(patch))
print(patch[:800])