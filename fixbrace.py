from pathlib import Path
p = Path('/home/g12233/miroboard-main/drivers/BootProgress/BootProgress.c')
s = p.read_text()
bad = "putc_raw('" + chr(10) + "');"
good = "putc_raw('\\n');"
n = s.count(bad)
print('bad occurrences', n)
s = s.replace(bad, good)
p.write_text(s)
print('fixed')