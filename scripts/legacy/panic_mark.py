from pathlib import Path
p = Path('/home/g12233/miroboard-main/drivers/BootProgress/BootProgress.c')
s = p.read_text()
anchor = '    panic_dump_log_tail(4);'
assert anchor in s, 'panic dump anchor'
if 'native_source_storage_marker' not in s.split('static void panic_halt')[0] and 'MIRO-MARK' not in s:
    ins = ('    panic_dump_log_tail(4);' + chr(10) +
           '    {' + chr(10) +
           '        extern volatile const char *native_source_storage_marker __attribute__((weak));' + chr(10) +
           '        const char *mk2 = (&native_source_storage_marker && native_source_storage_marker) ? native_source_storage_marker : "-";' + chr(10) +
           '        text_raw("MIRO-MARK "); text_raw(mk2); putc_raw(\'\\n\');' + chr(10) +
           '    }' + chr(10))
    s = s.replace(anchor, ins, 1)
p.write_text(s)
print('panic prints storage marker')