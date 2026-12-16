import re
p='/home/g12233/miroboard-main/drivers/BootProgress/BootProgress.c'
s=open(p).read()
if 'MIRO_AUTOTEST' not in s:
    block='''
/* ------------------------------------------------------------------------- */
/* miro unattended autotest: a compile-time mode drives early SMC experiments.
 * The build loop rebuilds with MIRO_AUTOTEST=1,2,3... and measures how long
 * the phone takes to come back on adb; no human at the screen is needed. */
#ifndef MIRO_AUTOTEST
#define MIRO_AUTOTEST 0
#endif

static uint64_t miro_smc_ret(uint64_t id, uint64_t a1, uint64_t a2)
{\n    register uint64_t x0 __asm__(\"x0\") = id;\n    register uint64_t x1 __asm__(\"x1\") = a1;\n    register uint64_t x2 __asm__(\"x2\") = a2;\n    __asm__ volatile (\"smc #0\" : \"+r\" (x0), \"+r\" (x1), \"+r\" (x2) : : \"x3\", \"x4\", \"x5\", \"x6\", \"x7\", \"x8\", \"x9\", \"x10\", \"x11\", \"x12\", \"x13\", \"x14\", \"x15\", \"x16\", \"x17\");\n    return x0;\n}

static void miro_wait_seconds(uint64_t seconds)
{\n    uint64_t freq = 0, start = 0, now = 0, need;\n    __asm__ volatile (\"mrs %0, cntfrq_el0\" : \"=r\" (freq));\n    __asm__ volatile (\"mrs %0, cntvct_el0\" : \"=r\" (start));\n    need = freq * seconds;\n    do { __asm__ volatile (\"mrs %0, cntvct_el0\" : \"=r\" (now)); } while ((now - start) < need);\n}

static void miro_autotest_early(void)
{\n#if MIRO_AUTOTEST\n    /* gh_virt_wdt SMC ABI: SET_TIME(bark, bite), CONTROL(3 enable/2 disable), PET */\n    miro_smc_ret(0x86000008, 0xffff, 0xffff);\n    miro_smc_ret(0x86000005, 3, 0);\n    miro_smc_ret(0x86000007, 0, 0);\n#if MIRO_AUTOTEST == 1\n    /* Prove the kernel runs and that PSCI warm reset works: reboot now. */\n    miro_smc_ret(0xC4000009, 0x80000000, 0);\n    miro_smc_ret(0x84000009, 0, 0);\n#elif MIRO_AUTOTEST == 2\n    /* If the pet took, the 12 s external bite is gone: reset 20 s after entry. */\n    miro_wait_seconds(20);\n    miro_smc_ret(0xC4000009, 0x80000000, 0);\n    miro_smc_ret(0x84000009, 0, 0);\n#elif MIRO_AUTOTEST == 3\n    /* If CONTROL(2) took, nothing bites; reset 20 s after entry, re-arm on failure. */\n    miro_smc_ret(0x86000005, 2, 0);\n    miro_wait_seconds(20);\n    miro_smc_ret(0xC4000009, 0x80000000, 0);\n    miro_smc_ret(0x84000009, 0, 0);\n    miro_smc_ret(0x86000008, 0xffff, 8000);\n    miro_smc_ret(0x86000005, 3, 0);\n#endif\n#endif\n}
'''
    anchor='void early_boot_progress_init(boot_args *args)'
    idx=s.find(anchor)
    assert idx>0
    s=s[:idx]+block+chr(10)+s[idx:]
    old='    miro_smc3(0x86000008, 65000, 65000); /* VIRT_WDT_SET_TIME */\n    miro_smc3(0x86000007, 0, 0); /* VIRT_WDT_PET */'
    assert old in s, 'old pet lines not found'
    s=s.replace(old, '    miro_autotest_early();')
    open(p,'w').write(s)
    print('autotest block inserted')
else:
    print('autotest already present')