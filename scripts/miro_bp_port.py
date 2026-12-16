#!/usr/bin/env python3
p='/home/g12233/miroboard-main/drivers/BootProgress/BootProgress.c'
s=open(p).read()
# includes + compatibility shims
if '#include "RamoopsLog.h"' not in s:
    s=s.replace('#include "PeripheralStatus.h"', '#include "PeripheralStatus.h"'+chr(10)+'#include "RamoopsLog.h"'+chr(10)+'#include "GunyahWdog.h"',1)
shim='''
/* iOS 26 port shims: the iOS 17 diagnostics used port internals that moved. */
#ifndef IO_DEAD
#define IO_DEAD ((ipc_object_t)(uintptr_t)~0ULL)
#endif
static inline int ios26_io_active(ipc_object_t o) { return o != 0 && o != IO_DEAD; }
static inline int ios26_io_otype(ipc_object_t o) { (void)o; return IOT_PORT; }
#define io_active(o) ios26_io_active((ipc_object_t)(o))
#define io_otype(o) ios26_io_otype((ipc_object_t)(o))
'''
anchor='#include <kern/early_boot_progress.h>'
if 'ios26_io_active' not in s:
    s=s.replace(anchor, anchor+shim,1)
# ip_specialreply no longer exists
s=s.replace('(unsigned)rp->ip_specialreply','0')
# hooks
import re
m=re.search(r'void early_boot_progress_init\(boot_args \*args\)\s*\{', s)
if m and 'ramoops_log_suspend' not in s:
    s=s[:m.end()]+chr(10)+'    ramoops_log_suspend();'+s[m.end():]
m=re.search(r'early_boot_progress_vm_ready\([^)]*\)\s*\{', s)
if m and 'ramoops_log_vm_ready' not in s:
    s=s[:m.end()]+chr(10)+'    (void)ramoops_log_vm_ready();'+s[m.end():]
m=re.search(r'void boot_progress_start\(void\)\s*\{', s)
if m and 'ramoops_log_start' not in s:
    s=s[:m.end()]+chr(10)+'    ramoops_log_start();'+chr(10)+'    gunyah_wdog_start();'+s[m.end():]
open(p,'w').write(s)
print('miro BP ported: shims', 'ios26_io_active' in s, 'hooks', 'ramoops_log_start' in s)