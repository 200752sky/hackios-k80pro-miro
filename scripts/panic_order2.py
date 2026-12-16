from pathlib import Path
p = Path('/home/g12233/miroboard-main/drivers/BootProgress/BootProgress.c')
s = p.read_text()
fs = s.index('text_raw("BACKTRACE (x29 chain, return addresses)')
ms = s.index('text_raw("MESSAGE N321')
ls_ = s.index('text_raw("last stage: ")')
frames = s[fs:ms]; msg = s[ms:ls_]
assert 'BACKTRACE' in frames and 'MESSAGE' in msg
s = s[:fs] + msg + frames + s[ls_:]
s = s.replace('panic_dump_log_tail(7);', 'panic_dump_log_tail(4);', 1)
p.write_text(s)
print('panic order: MESSAGE before BACKTRACE; log tail 4')