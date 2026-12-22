from pathlib import Path
p = Path('/home/g12233/miroboard-main/drivers/BootProgress/BootProgress.c')
s = p.read_text()
anchor = '    text_raw("srcstor "); text_raw(sb); putc_raw(\'\\n\');' + chr(10) + '}'
assert anchor in s, 'diag function end anchor'
add = ('    text_raw("srcstor "); text_raw(sb); putc_raw(\'\\n\');' + chr(10) +
       '    {' + chr(10) +
       '        unsigned cnt = stage_count < 3 ? stage_count : 3;' + chr(10) +
       '        for (unsigned i = stage_count - cnt; i < stage_count; i++) {' + chr(10) +
       '            text_raw("stg: "); text_raw(stages[i % HISTORY]); putc_raw(\'\\n\');' + chr(10) +
       '        }' + chr(10) +
       '    }' + chr(10) + '}')
s = s.replace(anchor, add, 1)
p.write_text(s)
print('diag page now prints last 3 stages')