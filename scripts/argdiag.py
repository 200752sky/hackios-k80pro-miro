from pathlib import Path
p = Path('/home/g12233/miroboard-main/drivers/BootProgress/BootProgress.c')
s = p.read_text()
anchor = '    value_raw("blk errs", (uint64_t)(&native_ufs_block_failures ? native_ufs_block_failures : 0));'
assert anchor in s
add = anchor + '''
    {
        extern int PE_parse_boot_argn(const char *, void *, int) __attribute__((weak_import));
        extern boot_args *PE_boot_args(void) __attribute__((weak_import));
        unsigned srcstor = 0, ufsroot = 0, dbg = 0;
        int rs = &PE_parse_boot_argn ? PE_parse_boot_argn("native-source-storage", &srcstor, sizeof(srcstor)) : 0;
        int ru = &PE_parse_boot_argn ? PE_parse_boot_argn("native-ufs-root", &ufsroot, sizeof(ufsroot)) : 0;
        int rdbg = &PE_parse_boot_argn ? PE_parse_boot_argn("debug", &dbg, sizeof(dbg)) : 0;
        value_raw("arg srcstor", rs ? (uint64_t)srcstor : 0xdead);
        value_raw("arg ufsroot", ru ? (uint64_t)ufsroot : 0xdead);
        value_raw("arg debug", rdbg ? (uint64_t)dbg : 0xdead);
        if (&PE_boot_args) {
            boot_args *ba = PE_boot_args();
            if (ba != 0) {
                const char *cl = ba->CommandLine;
                unsigned n = 0;
                text_raw("cmd: ");
                while (cl[n] != 0 && n < 160) {
                    putc_raw(cl[n]);
                    n++;
                }
                putc_raw('\n');
            }
        }
    }'''
s = s.replace(anchor, add, 1)
p.write_text(s)
print('boot arg diagnostics added')