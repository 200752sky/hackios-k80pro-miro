from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSKext.cpp')
s = p.read_text()
for n in ('load-entry','resolve','resolved','deps-done','exec-done','start-entry'):
    s = s.replace('"apfs:' + n + '"', '"k:' + n + '"')
old = '    if (native_source_storage_marker && strcmp(id, "com.apple.filesystems.apfs") == 0) {'
new = ('    if (native_source_storage_marker &&' + chr(10) +
       '        (strcmp(id, "com.apple.filesystems.apfs") == 0 ||' + chr(10) +
       '         strcmp(id, "com.apple.iokit.IOStorageFamily") == 0)) {')
assert old in s, 'helper condition anchor'
s = s.replace(old, new, 1)
old2 = '\t\tif (strcmp(getIdentifierCString(), "com.apple.filesystems.apfs") == 0) {'
new2 = ('\t\tif (strcmp(getIdentifierCString(), "com.apple.filesystems.apfs") == 0 ||' + chr(10) +
        '\t\t    strcmp(getIdentifierCString(), "com.apple.iokit.IOStorageFamily") == 0) {')
assert old2 in s, 'dep loop anchor'
s = s.replace(old2, new2, 1)
p.write_text(s)
print('neutral markers + IOStorageFamily dep skip applied')