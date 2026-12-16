from pathlib import Path
p = Path('/home/g12233/miroboard-main/drivers/BootProgress/BootProgress.c')
s = p.read_text()
anchor = 'static void poll(void *unused0, void *unused1)'
assert anchor in s
diag = r'''/* miro: root/UFS bring-up state, printed on the 30 s page and then frozen. */
static unsigned diag_frozen;

static void
dump_root_diagnostics(void)
{
    extern volatile uint32_t native_ufs_root_step __attribute__((weak));
    extern const char *volatile native_ufs_root_failure __attribute__((weak));
    extern void native_ufs_progress_text(char *, unsigned long) __attribute__((weak));
    extern volatile uint64_t native_ufs_block_reads __attribute__((weak));
    extern volatile uint64_t native_ufs_block_failures __attribute__((weak));
    extern int native_ufs_raw_ready(void) __attribute__((weak_import));
    extern int native_ufs_raw_status(void) __attribute__((weak_import));
    char prog[160];
    value_raw("root step", (uint64_t)(&native_ufs_root_step ? native_ufs_root_step : 0));
    if (&native_ufs_root_failure && native_ufs_root_failure != 0) {
        text_raw("root fail: ");
        text_raw(native_ufs_root_failure);
        putc_raw('\n');
    }
    value_raw("ufs ready", (uint64_t)(&native_ufs_raw_ready ? native_ufs_raw_ready() : 0));
    value_raw("ufs status", (uint64_t)(&native_ufs_raw_status ? native_ufs_raw_status() : 0));
    value_raw("blk reads", (uint64_t)(&native_ufs_block_reads ? native_ufs_block_reads : 0));
    value_raw("blk errs", (uint64_t)(&native_ufs_block_failures ? native_ufs_block_failures : 0));
    if (&native_ufs_progress_text) {
        prog[0] = 0;
        native_ufs_progress_text(prog, sizeof(prog));
        if (prog[0] != 0) {
            text_raw("progress: ");
            text_raw(prog);
            putc_raw('\n');
        }
    }
}

'''
s = s.replace(anchor, diag + anchor, 1)
old = '''            dump_filtered_log();'''
assert old in s
s = s.replace(old, '''            dump_filtered_log();
            dump_root_diagnostics();
            diag_frozen = 1;''', 1)
# freeze painting after diagnostics
old2 = '    if (framebuffer && !busy) {'
assert old2 in s
s = s.replace(old2, '    if (diag_frozen) { return; }' + chr(10) + old2, 1)
p.write_text(s)
print('root diagnostics page added')