from pathlib import Path
p = Path('/home/g12233/miroboard-main/drivers/BootProgress/BootProgress.c')
s = p.read_text()
anchor = 'static void poll(void *unused0, void *unused1)'
assert anchor in s, 'poll anchor'
helper = '''/* miro: show the tail of the kernel console ring on the early screen, so a stalled
 * boot stage can be read from a photo instead of guessed from stage names. */
static void
dump_kernel_log(void)
{
    extern char miro_log_ring[];
    extern volatile unsigned long miro_log_len;
    unsigned long len = miro_log_len;
    unsigned long i, start = 0;
    unsigned lines = 0;
    int col = 0;
    if (len == 0) {
        return;
    }
    for (i = len; i > 0; i--) {
        if (miro_log_ring[i - 1] == '\\n' && ++lines >= 26) {
            start = i;
            break;
        }
    }
    for (i = start; i < len; i++) {
        char c = miro_log_ring[i];
        if (c == '\\r') {
            continue;
        }
        if (c == '\\n') {
            putc('\\n');
            col = 0;
            continue;
        }
        if (col < (int)(width / CELL) - 1) {
            putc(c);
            col++;
        }
    }
    if (col) {
        putc('\\n');
    }
}

'''
s = s.replace(anchor, helper + anchor, 1)
old = '''            unsigned count = stage_count < HISTORY ? stage_count : HISTORY;
            for (unsigned i = stage_count - count; i < stage_count; i++) {
                text_raw(stages[i % HISTORY]); putc_raw('\\n');
            }
            text_raw(root_stage); putc_raw('\\n');
            text_raw(root_detail); putc_raw('\\n'); value_raw("root value", root_value);'''
new = '''            dump_kernel_log();
            text_raw(root_stage); putc_raw('\\n');
            text_raw(root_detail); putc_raw('\\n'); value_raw("root value", root_value);'''
assert old in s, 'stage dump block missing'
s = s.replace(old, new, 1)
p.write_text(s)
print('log dump added')