from pathlib import Path
ai=Path('osfmk/arm/arm_init.c')
a=ai.read_text()
start=a.index('\tpanic("miro-fixup-diag:')
end=a.index('miro_mmu_magic, miro_mmu_word0);', start)+len('miro_mmu_magic, miro_mmu_word0);')
new = (
    "\tpanic(\"miro-diag f=%d st=%d VP=%lu VS=%lu ST=%d MU=%016llx,%016llx B0=%016llx B1=%016llx W0=%016llx\",\n"
    "\t    miro_fileset_path, miro_kc_slide_ret, (unsigned long)miro_dbgb_pages, (unsigned long)miro_dbgb_sites,\n"
    "\t    miro_dbg_stop, (unsigned long long)miro_mmu_magic, (unsigned long long)miro_mmu_word0,\n"
    "\t    (unsigned long long)__static_ifinit_slots[0], (unsigned long long)__static_ifinit_slots[1], miro_rt_w0);"
)
a=a[:start]+new+a[end:]
ai.write_text(a)
print('compact panic written')