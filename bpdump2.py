from pathlib import Path
p = Path('/home/g12233/miroboard-main/drivers/BootProgress/BootProgress.c')
s = p.read_text()
anchor = 'static void poll(void *unused0, void *unused1)'
assert anchor in s
helper = r'''/* miro: print the kernel console lines that matter for the root/storage bring-up. */
static int log_line_match(const char *line, int n)
{
    static const char *keys[] = {
        "root", "Root", "ufs", "UFS", "storage", "Storage", "vroot", "policy",
        "apfs", "APFS", "IOBSD", "setconf", "mount", "Mount", "block",
        "PMGR", "pmgr", "clock", "CLK", "sheng", "Sheng", "native", "Native",
    };
    for (unsigned k = 0; k < sizeof(keys) / sizeof(keys[0]); k++) {
        const char *a = line, *b = keys[k];
        while (*a && *b && *a == *b) { a++; b++; }
        if (*b == 0) {
            return 1;
        }
    }
    (void)n;
    return 0;
}

static void
dump_filtered_log(void)
{
    extern char miro_log_ring[];
    extern volatile unsigned long miro_log_len;
    unsigned long len = miro_log_len, i = 0;
    unsigned printed = 0;
    if (len == 0) {
        return;
    }
    while (i < len && printed < 24) {
        unsigned long j = i, n = 0;
        char line[96];
        while (j < len && miro_log_ring[j] != '\n' && n + 1 < sizeof(line)) {
            char c = miro_log_ring[j];
            line[n++] = (c == '\r' || c == '\t') ? ' ' : c;
            j++;
        }
        while (j < len && miro_log_ring[j] != '\n') {
            j++;
        }
        line[n] = 0;
        if (n > 8 && log_line_match(line, (int)n)) {
            if (n > (unsigned)(width / CELL) - 1) {
                line[(width / CELL) - 1] = 0;
            }
            text_raw(line);
            putc_raw('\n');
            printed++;
        }
        i = (j < len) ? j + 1 : len;
    }
    value_raw("ufs ready", (uint64_t)(&native_ufs_raw_ready ? native_ufs_raw_ready() : 0));
    value_raw("ufs status", (uint64_t)(&native_ufs_raw_status ? native_ufs_raw_status() : 0));
}

'''
s = s.replace(anchor, helper + anchor, 1)
# extern declarations near top is not needed if we declare inside function; add inside helper via extern lines
helper2 = helper.replace('value_raw(\"ufs ready\"', 'extern int native_ufs_raw_ready(void) __attribute__((weak_import));' + chr(10) + '    extern int native_ufs_raw_status(void) __attribute__((weak_import));' + chr(10) + '    value_raw(\"ufs ready\"')
s = s.replace(helper, helper2, 1)
old_call = '            dump_kernel_log();'
assert old_call in s
s = s.replace(old_call, '            dump_filtered_log();', 1)
p.write_text(s)
print('filtered log dump added')