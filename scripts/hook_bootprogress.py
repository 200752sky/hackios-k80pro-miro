#!/usr/bin/env python3
import shutil, re
D='/home/g12233/miroboard-main/drivers/BootProgress'
B=D+'.bak-before-ramoops/BootProgress.c'
shutil.copyfile(B, D+'/BootProgress.c')
print('restored miro BootProgress.c', len(open(D+'/BootProgress.c').read()))
s=open(D+'/BootProgress.c').read()
if '#include "RamoopsLog.h"' not in s:
    s=s.replace('#include "PeripheralStatus.h"', '#include "PeripheralStatus.h"'+chr(10)+'#include "RamoopsLog.h"'+chr(10)+'#include "GunyahWdog.h"',1)
# hook early init
m=re.search(r'void early_boot_progress_init\(boot_args \*args\)\s*\{', s)
if m:
    s=s[:m.end()]+chr(10)+'    ramoops_log_suspend();'+s[m.end():]
    print('init hook added')
# hook vm ready
m=re.search(r'void early_boot_progress_vm_ready\(\)\s*\{', s)
if m:
    s=s[:m.end()]+chr(10)+'    (void)ramoops_log_vm_ready();'+s[m.end():]
    print('vm_ready hook added')
# hook boot_progress_start
m=re.search(r'void boot_progress_start\(void\)\s*\{', s)
if m:
    s=s[:m.end()]+chr(10)+'    ramoops_log_start();'+chr(10)+'    gunyah_wdog_start();'+s[m.end():]
    print('start hook added')
open(D+'/BootProgress.c','w').write(s)
print('hooks done')