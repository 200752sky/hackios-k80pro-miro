from pathlib import Path
p = Path('/home/g12233/miroboard-main/drivers/BootProgress/BootProgress.c')
s = p.read_text()
anchor = '            dump_root_diagnostics();' + chr(10)
assert anchor in s, 'diag call anchor'
if 'panic_dump_log_tail(4);' + chr(10) + '            text_raw(root_stage)' not in s:
    s = s.replace(anchor, anchor + '            panic_dump_log_tail(4);' + chr(10), 1)
p.write_text(s)
print('diag page now prints last 4 kernel log lines')