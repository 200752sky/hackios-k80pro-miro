from pathlib import Path
p = Path('/home/g12233/miroboard-main/drivers/BootProgress/BootProgress.c')
s = p.read_text()
# find diagnostics function start
start = s.index('static void' + chr(10) + 'dump_root_diagnostics(void)')
head_end = s.index('{', start) + 1
compact = (chr(10) + '    {' + chr(10) +
  '        extern volatile uint32_t native_source_storage_enter __attribute__((weak));' + chr(10) +
  '        extern volatile uint32_t native_source_storage_step __attribute__((weak));' + chr(10) +
  '        extern volatile const char *native_source_storage_marker __attribute__((weak));' + chr(10) +
  '        const char *mk = (&native_source_storage_marker && native_source_storage_marker != 0) ? native_source_storage_marker : "-";' + chr(10) +
  '        char sb[72];' + chr(10) +
  '        snprintf(sb, sizeof(sb), "srcstor e=%llx st=%llx m=%s",' + chr(10) +
  '                 (unsigned long long)(&native_source_storage_enter ? native_source_storage_enter : 0),' + chr(10) +
  '                 (unsigned long long)(&native_source_storage_step ? native_source_storage_step : 0), mk);' + chr(10) +
  '        text_raw(sb); putc_raw(\'\\n\');' + chr(10) +
  '    }')
s = s[:head_end] + compact + s[head_end:]
# remove old srcstor block (the one added earlier after arg debug)
old = ('    {' + chr(10) +
  '        extern volatile uint32_t native_source_storage_enter __attribute__((weak));' + chr(10) +
  '        extern volatile uint32_t native_source_storage_step __attribute__((weak));' + chr(10) +
  '        value_raw("srcstor enter", (uint64_t)(&native_source_storage_enter ? native_source_storage_enter : 0));' + chr(10) +
  '        value_raw("srcstor step", (uint64_t)(&native_source_storage_step ? native_source_storage_step : 0));' + chr(10) +
  '    }')
assert old in s, 'old srcstor block missing'
s = s.replace(old, '', 1)
# remove ring dump call to keep page short
s = s.replace('            dump_filtered_log();' + chr(10), '', 1)
# shorten cmd line
s = s.replace('while (cl[n] != 0 && n < 160) {', 'while (cl[n] != 0 && n < 34) {', 1)
p.write_text(s)
print('compact diagnostics page updated')