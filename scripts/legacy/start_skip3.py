from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSKext.cpp')
s = p.read_text()
si = s.index('OSKext::start(bool startDependenciesFlag)')
c = s.index('/* miro bring-up: no SEP/IMG4 environment; never execute AppleImage4 start code. */', si)
start = s.index('\tif (strcmp(getIdentifierCString(), "com.apple.security.AppleImage4")', c)
end = s.index('\t\tOSKextLog(this, kOSKextLogErrorLevel | kOSKextLogLoadFlag,', start)
clean = ('\tif (strcmp(getIdentifierCString(), "com.apple.security.AppleImage4") == 0 ||' + chr(10) +
         '\t    strcmp(getIdentifierCString(), "com.apple.kec.corecrypto") == 0 ||' + chr(10) +
         '\t    strcmp(getIdentifierCString(), "com.apple.kext.CoreTrust") == 0 ||' + chr(10) +
         '\t    strcmp(getIdentifierCString(), "com.apple.security.sandbox") == 0 ||' + chr(10) +
         '\t    strcmp(getIdentifierCString(), "com.apple.driver.AppleMobileFileIntegrity") == 0) {' + chr(10))
s = s[:start] + clean + s[end:]
p.write_text(s)
print('start skip block rebuilt')
s2 = p.read_text()
si2 = s2.index('OSKext::start(bool startDependenciesFlag)')
print(s2[si2:si2+800])