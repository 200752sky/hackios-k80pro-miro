from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSKext.cpp')
s = p.read_text()
anchor = 'OSReturn' + chr(10) + 'OSKext::load('
assert anchor in s, 'load definition anchor'
helper = ('extern "C" volatile const char *native_source_storage_marker;' + chr(10) +
          'static void miro_kext_stage(const char *id, const char *stage)' + chr(10) +
          '{' + chr(10) +
          '    if (native_source_storage_marker && strcmp(id, "com.apple.filesystems.apfs") == 0) {' + chr(10) +
          '        native_source_storage_marker = stage;' + chr(10) +
          '    }' + chr(10) +
          '}' + chr(10) + chr(10))
s = s.replace(anchor, helper + anchor, 1)
m1 = '\t    "Loading kext %s.",' + chr(10) + '\t    getIdentifierCString());'
assert m1 in s, 'loading kext anchor'
s = s.replace(m1, m1 + chr(10) + '\tmiro_kext_stage(getIdentifierCString(), "apfs:load-entry");', 1)
m2 = '\tif (!resolveDependencies()) {'
assert m2 in s, 'resolve anchor'
if 'apfs:resolve' not in s:
    s = s.replace(m2, '\tmiro_kext_stage(getIdentifierCString(), "apfs:resolve");' + chr(10) + m2, 1)
p.write_text(s)
print('helper and early markers added')