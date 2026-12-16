#!/usr/bin/env python3
"""Port RamoopsLog/GunyahWdog/UfsLog from the pagani driver tree into miroboard-26,
add the ramoops/wdog boot args, and extend build-boot-progress.py to compile them."""
import os, shutil, re, pathlib

M26='/home/g12233/miroboard-26'
PAG='/home/g12233/UniXNU-Pagani-Drivers/drivers/BootProgress'
DST=M26+'/drivers/BootProgress'
BAK=DST+'.bak-before-ramoops'

if not os.path.exists(BAK):
    shutil.copytree(DST, BAK)
    print('backup ->', BAK)

files=['BootProgress.c','GunyahWdog.c','GunyahWdog.h','RamoopsLog.c','RamoopsLog.h',
       'UfsLog.c','UfsLog.h','FrameRate.h','CrashTrace.h','StallProbe.h','CpuClock.h','PeripheralStatus.h','Entry.S']
for f in files:
    src=os.path.join(PAG,f)
    if not os.path.exists(src):
        print('MISSING in pagani:',f); continue
    shutil.copyfile(src, os.path.join(DST,f))
    print('copied',f, os.path.getsize(src))

# --- board-26.toml: add ramoops/wdog args
bt=M26+'/board-26.toml'
s=open(bt).read()
add=['pagani-ramoops=1','pagani-panic-reset=20','pagani-wdog=30']
need=[a for a in add if ('"'+a+'"') not in s]
if need:
    s=s.replace('  "pagani-platform-status=1",', ''.join('  "%s",'%a + chr(10) for a in need) + '  "pagani-platform-status=1",')
    open(bt,'w').write(s)
    print('board-26.toml appended:', need)
else:
    print('board-26.toml already has args')

# --- extend build-boot-progress.py to compile the new sources
bp=M26+'/scripts/build-boot-progress.py'
t=open(bp).read()
if 'RamoopsLog.o' not in t:
    anchor="    archive = output / 'libBootProgress.a'"
    insert='''    extra_objs = []
    for name in ('RamoopsLog', 'GunyahWdog', 'UfsLog'):
        src = source / (name + '.c')
        if not src.is_file():
            continue
        eobj = output / (name + '.o')
        ecmd = list(command)
        ecmd[-1] = str(eobj)
        ecmd = [c for c in ecmd if c not in ('-mgeneral-regs-only',)]
        subprocess.run(ecmd, cwd=record['directory'], check=True)
        extra_objs.append(eobj)
    archive = output / 'libBootProgress.a'
'''
    t=t.replace(anchor, insert, 1)
    t=t.replace("subprocess.run(['xcrun', 'ar', 'rcs', archive, obj, entry], check=True)",
                "subprocess.run(['xcrun', 'ar', 'rcs', archive, obj, entry] + [str(o) for o in extra_objs], check=True)")
    open(bp,'w').write(t)
    print('build-boot-progress.py extended')
else:
    print('build script already extended')

print('PORT_DONE')