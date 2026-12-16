from pathlib import Path
p = Path('/mnt/c/Users/G12233/Documents/deepseek-harness/default-workspace/_wifi/fixpac37.sh')
s = p.read_text()
bad = "struct.pack_into('<I',hdr,12,0\","
good = "struct.pack_into('<I',hdr,12,0)\","
if bad in s:
    s = s.replace(bad, good, 1)
    p.write_text(s)
    print('fixed pack line')
else:
    print('pattern not found, inspect file')
    import re
    for line in s.splitlines():
        if 'pack_into' in line: print(repr(line))