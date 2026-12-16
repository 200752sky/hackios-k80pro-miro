from pathlib import Path
p = Path('/home/g12233/miroboard-main/drivers/BootProgress/BootProgress.c')
s = p.read_text()
# 1) insert helper before panic_halt
anchor = 'static void panic_halt(void)'
assert anchor in s, 'panic_halt anchor'
helper = ['static void panic_dump_log_tail(int maxlines)','{','    extern char miro_log_ring[];','    extern volatile unsigned long miro_log_len;','    unsigned long len = miro_log_len;','    if (!len) { text_raw("LOG: <empty>"); putc_raw(\'\\n\'); return; }','    if (len > 524288ul) len = 524288ul;','    unsigned long pos = len; int nl = 0;','    while (pos > 0 && nl <= maxlines) { --pos; if (miro_log_ring[pos] == \'\\n\') ++nl; }','    if (pos > 0) ++pos;','    char line[40]; int n = 0; int shown = 0;','    for (unsigned long i = pos; i <= len && shown < maxlines; ++i) {','        char c = (i == len) ? \'\\n\' : miro_log_ring[i];','        if (c == \'\\n\') {','            line[n] = 0;','            if (n) { text_raw("L> "); text_raw(line); putc_raw(\'\\n\'); shown++; }','            n = 0;','            continue;','        }','        if (n < (int)sizeof(line) - 1 && (unsigned char)c >= 32 && (unsigned char)c < 127) line[n++] = c;','    }','    if (!shown) { text_raw("LOG: <no printable lines>"); putc_raw(\'\\n\'); }','}','']
s = s.replace(anchor, chr(10).join(helper) + anchor, 1)
assert 'static void panic_dump_log_tail(int maxlines)' in s
# 2) replace stall panic with direct screen report
old = ('            if (++stall_ticks == 45) {' + chr(10) +
       '                extern void panic(const char *, ...) __attribute__((noreturn));' + chr(10) +
       '                panic("miro: boot stalled at %s", stage_count ? stages[(stage_count - 1) % HISTORY] : "no stage");' + chr(10) +
       '            }')
new = ('            if (++stall_ticks == 45) {' + chr(10) +
       '                panic_state = 1; busy = 1;' + chr(10) +
       '                for (unsigned y = 0; y + LINE <= height; y += LINE) clear_line(y);' + chr(10) +
       '                row = 1; column = 0;' + chr(10) +
       '                text_raw("BOOT STALL; last stage:"); putc_raw(\'\\n\');' + chr(10) +
       '                text_raw(stage_count ? stages[(stage_count - 1) % HISTORY] : "none"); putc_raw(\'\\n\');' + chr(10) +
       '                text_raw("kernel log tail:"); putc_raw(\'\\n\');' + chr(10) +
       '                panic_dump_log_tail(10);' + chr(10) +
       '                return;' + chr(10) +
       '            }')
assert old in s, 'stall block missing'
s = s.replace(old, new, 1)
p.write_text(s)
print('stall report + helper installed')