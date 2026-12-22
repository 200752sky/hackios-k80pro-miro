from pathlib import Path
BS=chr(92); NL=chr(10)
p=Path('/home/g12233/miroboard-main/patches/xnu-26/zzzzzzzzz-miro-fixup-diag5.patch')
s=p.read_text()
bad='before1=%016llx'+NL+'+K=%llx'
good='before1=%016llx'+BS+'nK=%llx'
n=s.count(bad)
p.write_text(s.replace(bad,good))
print('replaced',n)
for line in p.read_text().splitlines():
    if 'K=%llx' in line or 'before1=' in line: print(repr(line))