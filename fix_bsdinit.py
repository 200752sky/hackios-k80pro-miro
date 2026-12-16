from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/bsd/kern/bsd_init.c')
s = p.read_text()
bad = 'void' + chr(10) + 'static void' + chr(10) + 'miro_srcstor_thread'
good = 'static void' + chr(10) + 'miro_srcstor_thread'
assert bad in s, 'bad prefix not found'
s = s.replace(bad, good, 1)
bad2 = '}' + chr(10) + chr(10) + 'bsd_init(void)'
good2 = '}' + chr(10) + chr(10) + 'void' + chr(10) + 'bsd_init(void)'
assert bad2 in s, 'bad bsd_init not found'
s = s.replace(bad2, good2, 1)
p.write_text(s)
print('bsd_init helper placement fixed')