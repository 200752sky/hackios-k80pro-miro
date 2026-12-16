from pathlib import Path
W=Path('/home/g12233/xnu-k90-first')
f=W/'bsd/conf/files'
s=f.read_text()
lines=[l for l in s.split(chr(10)) if 'bsd/miscfs/mockfs/' not in l]
f.write_text(chr(10).join(lines))
print('mockfs files removed from bsd/conf/files')
import subprocess
r=subprocess.run(['grep','-rn','options.*mockfs','config/'],cwd=W,capture_output=True,text=True)
print('mockfs options:', r.stdout[:800])