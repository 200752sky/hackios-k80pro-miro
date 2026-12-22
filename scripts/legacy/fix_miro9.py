from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/bsd/kern/bsd_init.c')
s = p.read_text()
bad = 'boot_progress_log("MIRO9: iokitbsdinit done");#if'
good = 'boot_progress_log("MIRO9: iokitbsdinit done");' + chr(10) + '#if'
assert bad in s, 'merged line missing'
s = s.replace(bad, good, 1)
p.write_text(s)
print('newline fixed')