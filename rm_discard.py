from pathlib import Path
import re
p = Path('/home/g12233/UniXNU-main/kits/XnuPrelink/fileset_emit.py')
s = p.read_text()
pat = re.compile(r'\n    # The source-built corecrypto14[^\n]*\n    # original kext out of the collection[^\n]*\n    # instead of Apple[^\n]*\n    closure\.discard\([^\n]*\)\n')
s2, n = pat.subn('\n', s, count=1)
print('removed', n)
p.write_text(s2)