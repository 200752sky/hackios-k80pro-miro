from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSKext.cpp')
s = p.read_text()
old = ('\tif (strcmp(getIdentifierCString(), "com.apple.security.AppleImage4") == 0) {' + chr(10) +
       '\t\tOSKextLog(this, kOSKextLogErrorLevel | kOSKextLogLoadFlag,' + chr(10) +
       '\t\t    "miro: skipping start of %s", getIdentifierCString());' + chr(10) +
       '\t\tresult = kOSReturnSuccess;' + chr(10) +
       '\t\tgoto finish;' + chr(10) +
       '\t}')
new = ('\tif (strcmp(getIdentifierCString(), "com.apple.security.AppleImage4") == 0 ||' + chr(10) +
       '\t    strcmp(getIdentifierCString(), "com.apple.iokit.IOStorageFamily") == 0) {' + chr(10) +
       '\t\tOSKextLog(this, kOSKextLogErrorLevel | kOSKextLogLoadFlag,' + chr(10) +
       '\t\t    "miro: skipping start of %s", getIdentifierCString());' + chr(10) +
       '\t\tresult = kOSReturnSuccess;' + chr(10) +
       '\t\tgoto finish;' + chr(10) +
       '\t}')
assert old in s, 'start skip anchor'
s = s.replace(old, new, 1)
p.write_text(s)
print('IOStorageFamily start skipped')