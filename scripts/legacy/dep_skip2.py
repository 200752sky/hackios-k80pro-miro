from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSKext.cpp')
s = p.read_text()
old = ('\t\t/* miro bring-up: no SEP/IMG4 hardware; never start AppleImage4. */' + chr(10) +
       '\t\tif (strcmp(dependency->getIdentifierCString(),' + chr(10) +
       '\t\t    "com.apple.security.AppleImage4") == 0) {' + chr(10) +
       '\t\t\tOSKextLog(this, kOSKextLogErrorLevel | kOSKextLogLoadFlag,' + chr(10) +
       '\t\t\t    "miro: skipping dependency %s (no IMG4 environment)",' + chr(10) +
       '\t\t\t    dependency->getIdentifierCString());' + chr(10) +
       '\t\t\tcontinue;' + chr(10) +
       '\t\t}')
new = ('\t\t/* miro bring-up: no SEP/IMG4 hardware; these dependency starts hang or crash' + chr(10) +
       '\t\t * were never initialized, so skip them and let the caller load anyway. */' + chr(10) +
       '\t\t{' + chr(10) +
       '\t\t\tconst char *depID = dependency->getIdentifierCString();' + chr(10) +
       '\t\t\tif (strcmp(depID, "com.apple.security.AppleImage4") == 0 ||' + chr(10) +
       '\t\t\t    strcmp(depID, "com.apple.kext.CoreTrust") == 0 ||' + chr(10) +
       '\t\t\t    strcmp(depID, "com.apple.security.sandbox") == 0 ||' + chr(10) +
       '\t\t\t    strcmp(depID, "com.apple.driver.AppleMobileFileIntegrity") == 0) {' + chr(10) +
       '\t\t\t\tOSKextLog(this, kOSKextLogErrorLevel | kOSKextLogLoadFlag,' + chr(10) +
       '\t\t\t\t    "miro: skipping dependency %s (no security environment)", depID);' + chr(10) +
       '\t\t\t\tcontinue;' + chr(10) +
       '\t\t\t}' + chr(10) +
       '\t\t}')
assert old in s, 'img4 skip block missing'
s = s.replace(old, new, 1)
p.write_text(s)
print('dependency skip list extended')