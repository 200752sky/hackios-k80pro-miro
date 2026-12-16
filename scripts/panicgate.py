from pathlib import Path
p = Path('/home/g12233/miroboard-main/package/SourceStorage.cpp')
s = p.read_text()
old = ('    unsigned enabled = 0;' + chr(10) +
       '    if (!PE_parse_boot_argn("native-source-storage", &enabled, sizeof(enabled)) || enabled != 1 || attempted)' + chr(10) +
       '        return;')
new = ('    unsigned enabled = 0;' + chr(10) +
       '    int parsed = PE_parse_boot_argn("native-source-storage", &enabled, sizeof(enabled));' + chr(10) +
       '    panic("SRCSTOR e=%u parsed=%d enabled=%u attempted=%u", native_source_storage_enter, parsed, enabled, attempted ? 1 : 0);' + chr(10) +
       '    if (!parsed || enabled != 1 || attempted)' + chr(10) +
       '        return;')
assert old in s, 'gate anchor'
s = s.replace(old, new, 1)
p.write_text(s)
print('panic diagnostic inserted')