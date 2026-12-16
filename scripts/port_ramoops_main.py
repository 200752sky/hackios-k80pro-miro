#!/usr/bin/env python3
import os, shutil
M1='/home/g12233/miroboard-main'
PAG='/home/g12233/UniXNU-Pagani-Drivers/drivers/BootProgress'
DST=M1+'/drivers/BootProgress'
BAK=DST+'.bak-before-ramoops'
if not os.path.exists(BAK):
    shutil.copytree(DST, BAK); print('backup', BAK)
files=['BootProgress.c','GunyahWdog.c','GunyahWdog.h','RamoopsLog.c','RamoopsLog.h',
       'UfsLog.c','UfsLog.h','FrameRate.h','CrashTrace.h','StallProbe.h','CpuClock.h','PeripheralStatus.h','Entry.S']
for f in files:
    src=os.path.join(PAG,f)
    if os.path.exists(src):
        shutil.copyfile(src, os.path.join(DST,f)); print('copied',f)
    else: print('missing',f)
bt=M1+'/board-26.toml'
s=open(bt).read()
add=['pagani-ramoops=1','pagani-panic-reset=20','pagani-wdog=30']
need=[a for a in add if ('"'+a+'"') not in s]
if need:
    s=s.replace('  "pagani-platform-status=1",', ''.join('  "%s",'%a + chr(10) for a in need) + '  "pagani-platform-status=1",')
    open(bt,'w').write(s); print('args added', need)
else: print('args already present')
# extend build script
bp=M1+'/scripts/build-boot-progress.py'
t=open(bp).read()
if 'RamoopsLog.o' not in t:
    anchor="    archive = output / 'libBootProgress.a'"
    insert='''    extra_objs = []
    for name in ('RamoopsLog', 'GunyahWdog', 'UfsLog'):
        csrc = source / (name + '.c')
        if not csrc.is_file():
            continue
        eobj = output / (name + '.o')
        ecmd = list(command)
        for i, value in enumerate(ecmd[:-1]):
            if value == '-o':
                ecmd[i + 1] = str(eobj)
                break
        ecmd[-1] = str(csrc)
        ecmd = [c for c in ecmd if c != '-mgeneral-regs-only']
        subprocess.run(ecmd, cwd=record['directory'], check=True)
        extra_objs.append(eobj)
'''
    t=t.replace(anchor, insert, 1)
    t=t.replace("subprocess.run(['xcrun', 'ar', 'rcs', archive, obj, entry], check=True)", "subprocess.run(['xcrun', 'ar', 'rcs', archive, obj, entry] + [str(o) for o in extra_objs], check=True)")
    open(bp,'w').write(t); print('build script extended')
else: print('build script already extended')
print('PORT_MAIN_DONE')