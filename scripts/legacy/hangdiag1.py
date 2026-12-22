from pathlib import Path
p = Path('/home/g12233/miroboard-main/drivers/BootProgress/BootProgress.c')
s = p.read_text()
# 1) add log-tail dump helper before panic_halt
anchor = 'static void panic_halt(void)'
assert anchor in s, 'panic_halt anchor missing'
helper = ('static void panic_dump_log_tail(int maxlines)' + chr(10) +
'{' + chr(10) +
    '    extern char miro_log_ring[];' + chr(10) +
    '    extern volatile unsigned long miro_log_len;' + chr(10) +
    '    unsigned long len = miro_log_len;' + chr(10) +
    '    if (!len) { text_raw("LOG: <empty>"); putc_raw(\'\\n\'); return; }' + chr(10) +
    '    if (len > 524288ul) len = 524288ul;' + chr(10) +
    '    unsigned long pos = len; int nl = 0;' + chr(10) +
    '    while (pos > 0 && nl <= maxlines) { --pos; if (miro_log_ring[pos] == \'\\n\') ++nl; }' + chr(10) +
    '    if (pos > 0) ++pos;' + chr(10) +
    '    char line[40]; int n = 0; int shown = 0;' + chr(10) +
    '    for (unsigned long i = pos; i <= len && shown < maxlines; ++i) {' + chr(10) +
    '        char c = (i == len) ? \'\\n\' : miro_log_ring[i];' + chr(10) +
    '        if (c == \'\\n\') {' + chr(10) +
    '            line[n] = 0;' + chr(10) +
    '            if (n) { text_raw("L> "); text_raw(line); putc_raw(\'\\n\'); shown++; }' + chr(10) +
    '            n = 0;' + chr(10) +
    '            continue;' + chr(10) +
    '        }' + chr(10) +
    '        if (n < (int)sizeof(line) - 1 && (unsigned char)c >= 32 && (unsigned char)c < 127) line[n++] = c;' + chr(10) +
    '    }' + chr(10) +
    '    if (!shown) { text_raw("LOG: <no printable lines>"); putc_raw(\'\\n\'); }' + chr(10) +
'}' + chr(10) + chr(10))
s = s.replace(anchor, helper + anchor, 1)
# 2) call it right after the MPIDR line in the panic printer
anchor2 = 'value_raw("MPIDR", mpidr_value);\n' if 'value_raw("MPIDR", mpidr_value);' in s else None
print('mpidr anchor:', anchor2 is not None)