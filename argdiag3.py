from pathlib import Path
import re
p = Path('/home/g12233/miroboard-main/drivers/BootProgress/BootProgress.c')
s = p.read_text()
s = re.sub(r'(PE_parse_boot_argn\([^;]*\)) : 0;', r'\1;', s)
p.write_text(s)
print('fixed dangling ternary')