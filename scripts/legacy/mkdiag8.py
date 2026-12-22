import subprocess, pathlib
T=pathlib.Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work')
ai=T/'osfmk/arm/arm_init.c'; dh=T/'osfmk/mach/dyld_kernel_fixups.h'
a=ai.read_text(); h=dh.read_text(); a0=a; h0=h
assert 'miro_dbgb_sites' in a and 'miro_dbgb_sites' in h
# arm globals ring
a=a.replace('volatile int miro_dbgb_seg, miro_dbgb_page, miro_dbg_stop;', 'volatile int miro_dbgb_seg, miro_dbgb_page, miro_dbg_stop;\nvolatile unsigned long miro_ring_n;\nunsigned long miro_ring_addr[16];\nunsigned long miro_ring_raw[16];',1)
# panic prints first 6 ring entries as addr,raw pairs
a=a.replace('VP=%lu VS=%lu VSEG=%d VPAGE=%d STOP=%d",', 'VP=%lu VS=%lu VSEG=%d VPAGE=%d STOP=%d\nRN=%lu R0=%llx,%llx R1=%llx,%llx R2=%llx,%llx\nR3=%llx,%llx R4=%llx,%llx R5=%llx,%llx",',1)
a=a.replace('(unsigned long)miro_dbgb_pages, (unsigned long)miro_dbgb_sites, miro_dbgb_seg, miro_dbgb_page, miro_dbg_stop);', '(unsigned long)miro_dbgb_pages, (unsigned long)miro_dbgb_sites, miro_dbgb_seg, miro_dbgb_page, miro_dbg_stop,\n\t    (unsigned long)miro_ring_n,\n\t    miro_ring_addr[0], miro_ring_raw[0], miro_ring_addr[1], miro_ring_raw[1],\n\t    miro_ring_addr[2], miro_ring_raw[2], miro_ring_addr[3], miro_ring_raw[3],\n\t    miro_ring_addr[4], miro_ring_raw[4], miro_ring_addr[5], miro_ring_raw[5]);',1)
# dyld: record in fixup_value
anchor='''\tswitch (segInfo->pointer_format) {\n#if __LP64__\n\tcase DYLD_CHAINED_PTR_64_KERNEL_CACHE:'''
assert anchor in h, 'switch anchor'
ins='''\t{ extern volatile unsigned long miro_ring_n; extern unsigned long miro_ring_addr[16], miro_ring_raw[16];\n\t  unsigned long rn = miro_ring_n; if (rn < 16) { miro_ring_addr[rn] = (unsigned long)(uintptr_t)fixupLoc; miro_ring_raw[rn] = fixupLoc->raw64; } miro_ring_n = rn + 1; }\n'''
h=h.replace(anchor, ins+anchor,1)
pathlib.Path('/tmp/ai8_base.c').write_text(a0); pathlib.Path('/tmp/ai8_new.c').write_text(a)
pathlib.Path('/tmp/dh8_base.h').write_text(h0); pathlib.Path('/tmp/dh8_new.h').write_text(h)
p1=subprocess.run(['diff','-u','--label','a/osfmk/arm/arm_init.c','--label','b/osfmk/arm/arm_init.c','/tmp/ai8_base.c','/tmp/ai8_new.c'],capture_output=True,text=True).stdout
p2=subprocess.run(['diff','-u','--label','a/osfmk/mach/dyld_kernel_fixups.h','--label','b/osfmk/mach/dyld_kernel_fixups.h','/tmp/dh8_base.h','/tmp/dh8_new.h'],capture_output=True,text=True).stdout
patch=p1+p2
open('/tmp/miro-fixup-diag8.patch','w').write(patch)
print('patch8 bytes',len(patch))
print(p2[:1200])