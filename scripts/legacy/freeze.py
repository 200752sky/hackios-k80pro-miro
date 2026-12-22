from pathlib import Path
p = Path('/home/g12233/miroboard-main/drivers/BootProgress/BootProgress.c')
s = p.read_text()
# 1) add srcstor counters to diagnostics
anchor = '    value_raw("arg debug", rdbg ? (uint64_t)dbg : 0xdead);'
assert anchor in s
add = anchor + chr(10) + ('    {' + chr(10) +
       '        extern volatile uint32_t native_source_storage_enter __attribute__((weak));' + chr(10) +
       '        extern volatile uint32_t native_source_storage_step __attribute__((weak));' + chr(10) +
       '        value_raw("srcstor enter", (uint64_t)(&native_source_storage_enter ? native_source_storage_enter : 0));' + chr(10) +
       '        value_raw("srcstor step", (uint64_t)(&native_source_storage_step ? native_source_storage_step : 0));' + chr(10) +
       '    }')
s = s.replace(anchor, add, 1)
# 2) freeze screen right after printing diagnostics
old = ('            dump_root_diagnostics();' + chr(10) +
       '            diag_frozen = 1;' + chr(10) +
       '            text_raw(root_stage); putc_raw(\'\\n\');' + chr(10) +
       '            text_raw(root_detail); putc_raw(\'\\n\'); value_raw("root value", root_value);')
new = ('            dump_root_diagnostics();' + chr(10) +
       '            text_raw(root_stage); putc_raw(\'\\n\');' + chr(10) +
       '            text_raw(root_detail); putc_raw(\'\\n\'); value_raw("root value", root_value);' + chr(10) +
       '            diag_frozen = 1;' + chr(10) +
       '            goto schedule;')
assert old in s, 'freeze block anchor'
s = s.replace(old, new, 1)
p.write_text(s)
print('freeze + srcstor counters added')