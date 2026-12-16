from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSKext.cpp')
s = p.read_text()
old = ('\t    strcmp(getIdentifierCString(), "com.apple.iokit.IOStorageFamily") == 0 ||' + chr(10) +
       '\t    strcmp(getIdentifierCString(), "com.apple.kec.corecrypto") == 0) {')
new = '\t    strcmp(getIdentifierCString(), "com.apple.kec.corecrypto") == 0) {'
assert old in s, 'start skip two-line anchor'
s = s.replace(old, new, 1)
p.write_text(s)
print('IOStorageFamily start re-enabled; corecrypto skipped')