import re
p='/home/g12233/miroboard-main/drivers/BootProgress/BootProgress.c'
s=open(p).read()
# remove old autotest block if present
start=s.find('/* miro unattended autotest')
if start<0: start=s.find('/* ------------------------------------------------------------------------- */\n/* miro unattended autotest')
if start>=0:
    end=s.find('void early_boot_progress_init(boot_args *args)')
    # find preceding helper start: cut from the comment marker to function
    s=s[:start]+s[end:]
block='''
/* miro unattended autotest: a compile-time mode drives early SMC/PSCI experiments.
 * The build loop rebuilds with MIRO_AUTOTEST=1..6 and measures how long the phone
 * takes to come back on adb; no human at the screen is needed. */
#ifndef MIRO_AUTOTEST
#define MIRO_AUTOTEST 0
#endif

static uint64_t miro_smc_call(uint64_t id, uint64_t a1, uint64_t a2)
{\n    register uint64_t x0 __asm__(\"x0\") = id;\n    register uint64_t x1 __asm__(\"x1\") = a1;\n    register uint64_t x2 __asm__(\"x2\") = a2;\n    __asm__ volatile (\"smc #0\" : \"+r\" (x0), \"+r\" (x1), \"+r\" (x2) : : \"x3\", \"x4\", \"x5\", \"x6\", \"x7\", \"x8\", \"x9\", \"x10\", \"x11\", \"x12\", \"x13\", \"x14\", \"x15\", \"x16\", \"x17\", \"memory\");\n    return x0;\n}

static void miro_wait_seconds(uint64_t seconds)
{\n    uint64_t freq = 0, start = 0, now = 0, need;\n    __asm__ volatile (\"mrs %0, cntfrq_el0\" : \"=r\" (freq));\n    __asm__ volatile (\"mrs %0, cntvct_el0\" : \"=r\" (start));\n    need = freq * seconds;\n    do { __asm__ volatile (\"mrs %0, cntvct_el0\" : \"=r\" (now)); } while ((now - start) < need);\n}

static void miro_psci_reset(void)
{\n    /* PSCI SYSTEM_RESET2 architectural warm reboot, then SYSTEM_RESET as fallback. */\n    miro_smc_call(0xC4000009, 0x80000000, 0);\n    miro_smc_call(0x84000009, 0, 0);\n}

static void miro_autotest_early(void)
{\n#if MIRO_AUTOTEST\n#if MIRO_AUTOTEST == 1\n    miro_psci_reset();\n#elif MIRO_AUTOTEST == 2\n    miro_smc_call(0x86000008, 0xffff, 0xffff);\n    miro_smc_call(0x86000005, 3, 0);\n    miro_smc_call(0x86000007, 0, 0);\n    miro_wait_seconds(20);\n    miro_psci_reset();\n#elif MIRO_AUTOTEST == 3\n    miro_smc_call(0x86000005, 2, 0);\n    miro_wait_seconds(20);\n    miro_psci_reset();\n    miro_smc_call(0x86000008, 0xffff, 8000);\n    miro_smc_call(0x86000005, 3, 0);\n#elif MIRO_AUTOTEST == 4\n    miro_wait_seconds(20);\n    miro_psci_reset();\n#elif MIRO_AUTOTEST == 5\n    miro_smc_call(0x86000008, 0xffff, 0xffff);\n    miro_smc_call(0x86000005, 3, 0);\n    miro_smc_call(0x86000007, 0, 0);\n#endif\n#endif\n}

'''
anchor='void early_boot_progress_init(boot_args *args)'
idx=s.find(anchor)
assert idx>0
s=s[:idx]+block+s[idx:]
# call it at the very start of early init
bidx=s.find('{', s.find(anchor))
s=s[:bidx+1]+'\n    miro_autotest_early();'+s[bidx+1:]
open(p,'w').write(s)
print('new autotest block installed')