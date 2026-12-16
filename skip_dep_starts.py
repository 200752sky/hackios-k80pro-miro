from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSKext.cpp')
s = p.read_text()
si = s.index('OSKext::start(bool startDependenciesFlag)')
anchor = s.index('\t\tif (strcmp(getIdentifierCString(), "com.apple.iokit.IOStorageFamily") == 0) {', si)
ins = ('\t\tif (strcmp(getIdentifierCString(), "com.apple.iokit.IOStorageFamily") == 0) {' + chr(10) +
       '\t\t\tcontinue;' + chr(10) +
       '\t\t}' + chr(10))
if ins not in s:
    s = s[:anchor] + ins + s[anchor:]
    p.write_text(s)
    print('IOStorageFamily dependency starts skipped')
else:
    print('already present')