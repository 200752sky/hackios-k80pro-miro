from pathlib import Path
import re
p = Path('/home/g12233/miroboard-main/drivers/BootProgress/BootProgress.c')
s = p.read_text()
pat = re.compile(r'boot_args \*ba = PE_boot_args\(\);\s*if \(ba != 0\) \{\s*const char \*cl = ba->CommandLine;')
rep = 'const char *cl = PE_boot_args();' + chr(10) + '            if (cl != 0) {'
s2, n = pat.subn(rep, s, count=1)
print('replacements', n)
p.write_text(s2)