import re, subprocess
from pathlib import Path
W=Path('/home/g12233/xnu-k90-first')
P=Path('/home/g12233/UniXNU-main/patches/xnu-12377/bcm2837-machine-config.patch')
s=P.read_text()
parts=re.split(r'(?m)^diff --git ', s)[1:]
def extract(part):
    # return new-file body lines for a new file hunk
    out=[]
    body=False
    for line in part.split(chr(10)):
        if line.startswith('new file mode'): body=True; continue
        if body and line.startswith('@@'): body='hdr'; continue
        if body=='hdr': body='body'; continue
        if body=='body':
            if line.startswith('+'): out.append(line[1:])
            elif line.startswith('diff --git'): break
            elif line=='' and out: out.append('')
    return out
for part in parts:
    if part.startswith('a/config/MASTER.arm64.bcm2837'):
        body=extract(part)
        t=W/'config/MASTER.arm64.bcm2837'; t.write_text(chr(10).join(body)+chr(10)); print('wrote', t, len(body))
    elif part.startswith('a/pexpert/pexpert/arm64/BCM2837.h'):
        body=extract(part)
        t=W/'pexpert/pexpert/arm64/BCM2837.h'; t.write_text(chr(10).join(body)+chr(10)); print('wrote', t, len(body))
# apply selected files
r=subprocess.run(['git','apply','--include=osfmk/arm64/proc_reg.h','--include=pexpert/pexpert/arm64/Makefile','--include=pexpert/pexpert/arm64/board_config.h',str(P)],cwd=W,capture_output=True,text=True)
print('apply selected rc', r.returncode, r.stderr[-300:])
# edit MakeInc.def
t=W/'makedefs/MakeInc.def'
d=t.read_text()
old='SUPPORTED_ARM64_MACHINE_CONFIGS = T6000 T6020 T6030 T6031 T6041 T6050 T8101 T8103 T8112 T8122 T8132 T8142 VMAPPLE'
new='SUPPORTED_ARM64_MACHINE_CONFIGS = BCM2837 T6000 T6020 T6030 T6031 T6041 T6050 T8101 T8103 T8112 T8122 T8132 T8142 VMAPPLE'
assert old in d, 'supported line not found'
d=d.replace(old,new,1)
anchor='MACHINE_FLAGS_ARM64_T8101 = '
assert anchor in d
d=d.replace(anchor, 'MACHINE_FLAGS_ARM64_BCM2837 = -DARM64_BOARD_CONFIG_BCM2837'+chr(10)+anchor,1)
t.write_text(d)
print('MakeInc.def patched')