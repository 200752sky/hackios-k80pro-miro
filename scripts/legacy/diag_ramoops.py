from pathlib import Path
p = Path('/home/g12233/miroboard-main/drivers/BootProgress/BootProgress.c')
s = p.read_text()
anchor = '    snprintf(sb, sizeof(sb), "e=%llx st=%llx m=%s",'
assert anchor in s, 'srcstor line anchor'
ins = ('    {' + chr(10) +
       '        extern const char *ramoops_log_status(void) __attribute__((weak_import));' + chr(10) +
       '        if (ramoops_log_status) { text_raw("ramoops: "); text_raw(ramoops_log_status()); putc_raw(\'\\n\'); }' + chr(10) +
       '    }' + chr(10))
s = s.replace(anchor, ins + anchor, 1)
p.write_text(s)
print('ramoops status added to diag page')