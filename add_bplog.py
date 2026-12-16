from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/bsd/kern/bsd_init.c')
s = p.read_text()
anchor = '#include <kern/boot_progress.h>'
assert anchor in s, 'boot_progress header anchor'
if 'extern void boot_progress_log(const char *);' not in s:
    s = s.replace(anchor, anchor + chr(10) + 'extern void boot_progress_log(const char *);', 1)
p.write_text(s)
print('boot_progress_log prototype added')