from pathlib import Path
p = Path('/home/g12233/miroboard-main/drivers/BootProgress/BootProgress.c')
s = p.read_text()
start = s.index('static void' + chr(10) + 'dump_root_diagnostics(void)')
end = s.index(chr(10) + '}' + chr(10), start) + len(chr(10) + '}' + chr(10))
new = ('static void' + chr(10) + 'dump_root_diagnostics(void)' + chr(10) + '{' + chr(10) +
  '    extern volatile uint32_t native_ufs_root_step __attribute__((weak));' + chr(10) +
  '    extern const char *volatile native_ufs_root_failure __attribute__((weak));' + chr(10) +
  '    extern volatile uint64_t native_ufs_block_reads __attribute__((weak));' + chr(10) +
  '    extern volatile uint64_t native_ufs_block_failures __attribute__((weak));' + chr(10) +
  '    extern int native_ufs_raw_ready(void) __attribute__((weak_import));' + chr(10) +
  '    extern int native_ufs_raw_status(void) __attribute__((weak_import));' + chr(10) +
  '    extern volatile uint32_t native_source_storage_enter __attribute__((weak));' + chr(10) +
  '    extern volatile uint32_t native_source_storage_step __attribute__((weak));' + chr(10) +
  '    extern volatile const char *native_source_storage_marker __attribute__((weak));' + chr(10) +
  '    const char *mk = (&native_source_storage_marker && native_source_storage_marker != 0) ? native_source_storage_marker : "-";' + chr(10) +
  '    char sb[72];' + chr(10) +
  '    value_raw("root step", (uint64_t)(&native_ufs_root_step ? native_ufs_root_step : 0));' + chr(10) +
  '    if (&native_ufs_root_failure && native_ufs_root_failure != 0) {' + chr(10) +
  '        text_raw("root fail: "); text_raw(native_ufs_root_failure); putc_raw(\'\\n\');' + chr(10) +
  '    }' + chr(10) +
  '    value_raw("ufs ready", (uint64_t)(&native_ufs_raw_ready ? native_ufs_raw_ready() : 0));' + chr(10) +
  '    value_raw("ufs status", (uint64_t)(&native_ufs_raw_status ? native_ufs_raw_status() : 0));' + chr(10) +
  '    value_raw("blk reads", (uint64_t)(&native_ufs_block_reads ? native_ufs_block_reads : 0));' + chr(10) +
  '    value_raw("blk errs", (uint64_t)(&native_ufs_block_failures ? native_ufs_block_failures : 0));' + chr(10) +
  '    snprintf(sb, sizeof(sb), "e=%llx st=%llx m=%s",' + chr(10) +
  '             (unsigned long long)(&native_source_storage_enter ? native_source_storage_enter : 0),' + chr(10) +
  '             (unsigned long long)(&native_source_storage_step ? native_source_storage_step : 0), mk);' + chr(10) +
  '    text_raw("srcstor "); text_raw(sb); putc_raw(\'\\n\');' + chr(10) +
  '}' + chr(10))
s = s[:start] + new + s[end:]
p.write_text(s)
print('diagnostics function rewritten')