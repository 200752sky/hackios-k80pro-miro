from pathlib import Path
p = Path('/mnt/c/Users/G12233/Documents/deepseek-harness/default-workspace/_wifi/fixpac37.sh')
s = p.read_text()
bad = "struct.pack_into('<I',hdr,12,0" + chr(10)
good = "struct.pack_into('<I',hdr,12,0)" + chr(10)
assert bad in s, 'line not found'
s = s.replace(bad, good, 1)
p.write_text(s)
print('fixed')