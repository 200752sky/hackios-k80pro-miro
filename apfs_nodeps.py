from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSKext.cpp')
s = p.read_text()
anchor = '\t\t/* miro bring-up: no SEP/IMG4 hardware; these dependency starts hang or crash'
assert anchor in s, 'dep skip anchor missing'
ins = ('\t\t/* miro bring-up: APFS must load without starting any of its dependencies. */' + chr(10) +
       '\t\tif (strcmp(getIdentifierCString(), "com.apple.filesystems.apfs") == 0) {' + chr(10) +
       '\t\t\tcontinue;' + chr(10) +
       '\t\t}' + chr(10))
s = s.replace(anchor, ins + anchor, 1)
p.write_text(s)
print('APFS dependency loop skipped')