import subprocess, re, os, shutil
T='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work'
f=T+'/osfmk/arm/arm_init.c'
s=open(f).read()
orig=s
# 1) globals after dyld include block
anchor='#define dyldLogFunc(msg, ...)\n#include <mach/dyld_kernel_fixups.h>\n'
diag='''
/* miro plan-A fixup diagnostic (temporary) */
extern void panic(const char *, ...);
int miro_fileset_path;
int miro_kc_slide_ret;
extern uint64_t __static_ifinit_slots[] __asm("section$start$__BOOTDATA$__static_ifinit");
'''
assert anchor in s
s=s.replace(anchor, anchor+diag, 1)
# 2) fileset branch marker
a2='if (kernel_mach_header_is_in_fileset(k_mh)) {'
s=s.replace(a2, a2+'\n\t\tmiro_fileset_path = 1;', 1)
# 3) capture return
a3='\t\tkernel_collection_slide((struct mach_header_64 *)kc_mh, collection_base_pointers);'
assert a3 in s
s=s.replace(a3, '\t\tmiro_kc_slide_ret = kernel_collection_slide((struct mach_header_64 *)kc_mh, collection_base_pointers);', 1)
# 4) else branch marker
a4='''\t} else {
\t\t/*
\t\t * Static kernelcache: iBoot slid kernel MachO vmaddrs, determine slide
\t\t * using hardcoded kernel link address
\t\t */'''
assert a4 in s
s=s.replace(a4, '\t} else {\n\t\tmiro_fileset_path = 0;\n\t\t/*\n\t\t * Static kernelcache: iBoot slid kernel MachO vmaddrs, determine slide\n\t\t * using hardcoded kernel link address\n\t\t */',1)
# 5) panic in arm_static_if_init
a5='''void arm_static_if_init(boot_args *args);
MARK_AS_FIXUP_TEXT void
arm_static_if_init(boot_args *args)
{
\tstatic_if_init(args->CommandLine);
}'''
assert a5 in s
new5='''void arm_static_if_init(boot_args *args);
MARK_AS_FIXUP_TEXT void
arm_static_if_init(boot_args *args)
{
\tpanic("miro-fixup-diag: fileset=%d slide_ret=%d slot0=%016llx slot1=%016llx",
\t    miro_fileset_path, miro_kc_slide_ret,
\t    (unsigned long long)__static_ifinit_slots[0],
\t    (unsigned long long)__static_ifinit_slots[1]);
\tstatic_if_init(args->CommandLine);
}'''
s=s.replace(a5,new5,1)
open('/tmp/arm_init_orig.c','w').write(orig)
open('/tmp/arm_init_diag.c','w').write(s)
r=subprocess.run(['diff','-u','--label','a/osfmk/arm/arm_init.c','--label','b/osfmk/arm/arm_init.c','/tmp/arm_init_orig.c','/tmp/arm_init_diag.c'],capture_output=True,text=True)
patch=r.stdout
open('/tmp/miro-fixup-diag.patch','w').write(patch)
print('patch bytes',len(patch))
print(patch[:1500])