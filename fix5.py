from pathlib import Path
BS=chr(92); NL=chr(10)
bad='before1=%016llx'+NL+'+K=%llx'
good='before1=%016llx'+BS+'nK=%llx'
for p in (Path('/tmp/miro-fixup-diag5.patch'), Path('/home/g12233/miroboard-main/patches/xnu-26/zzzzzzzzz-miro-fixup-diag5.patch')):
    s=p.read_text()
    n=s.count(bad)
    p.write_text(s.replace(bad,good))
    print('file',p,'replaced',n)