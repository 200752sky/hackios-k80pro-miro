from pathlib import Path
p=Path('/home/g12233/miroboard-main/drivers/BootProgress/BootProgress.c')
s=p.read_text()
anchor='void early_boot_progress_mmu_on(void) { early_boot_stage = 3; boot_progress_stage("S3: MMU enabled"); }'
assert anchor in s, 'mmu_on anchor missing'
glob='volatile unsigned long long miro_mmu_magic, miro_mmu_word0;\n'
if 'miro_mmu_magic' not in s:
    s=s.replace('uint64_t early_boot_args_pa, early_boot_phys_base, early_boot_virt_base;', glob+'uint64_t early_boot_args_pa, early_boot_phys_base, early_boot_virt_base;',1)
rep=('void early_boot_progress_mmu_on(void) {\n'
     '    miro_mmu_magic = *(volatile unsigned long long *)0xfffffff007004000ULL;\n'
     '    miro_mmu_word0 = *(volatile unsigned long long *)0xfffffff007c88000ULL;\n'
     '    early_boot_stage = 3; boot_progress_stage("S3: MMU enabled"); }')
s=s.replace(anchor, rep, 1)
p.write_text(s)
print('BootProgress patched')