p='/home/g12233/miroboard-main/drivers/BootProgress/BootProgress.c'
s=open(p).read()
helper='''
/* miro: one SMCCC fast call over SMC #0 (SMC32 convention), as the loader does for the
 * Gunyah hypervisor watchdog. Used to test whether that watchdog is what resets us at ~42 s. */
static void miro_smc3(uint64_t id, uint64_t a1, uint64_t a2)
{\n    register uint64_t x0 __asm__(\"x0\") = id;\n    register uint64_t x1 __asm__(\"x1\") = a1;\n    register uint64_t x2 __asm__(\"x2\") = a2;\n    __asm__ volatile (\"smc #0\" : \"+r\" (x0), \"+r\" (x1), \"+r\" (x2) : : \"x3\", \"x4\", \"x5\", \"x6\", \"x7\", \"x8\", \"x9\", \"x10\", \"x11\", \"x12\", \"x13\", \"x14\", \"x15\", \"x16\", \"x17\");\n}
'''
if 'miro_smc3' not in s:
    anchor='void early_boot_progress_init(boot_args *args)'
    idx=s.find(anchor)
    assert idx>0
    # insert helper before function; then pet calls at function start
    s=s[:idx]+helper+chr(10)+s[idx:]
    brace=s.find('{', s.find(anchor))
    calls='\n    miro_smc3(0x86000008, 65000, 65000); /* VIRT_WDT_SET_TIME */\n    miro_smc3(0x86000007, 0, 0); /* VIRT_WDT_PET */'
    s=s[:brace+1]+calls+s[brace+1:]
    open(p,'w').write(s)
    print('pet hack inserted')
else: print('already')