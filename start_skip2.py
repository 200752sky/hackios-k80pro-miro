from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSKext.cpp')
s = p.read_text()
# 1) fix start skip list precisely: find start function, then the AppleImage4 skip within it
si = s.index('OSKext::start(bool startDependenciesFlag)')
block_start = s.index('/* miro bring-up: no SEP/IMG4 environment; never execute AppleImage4 start code. */', si)
target = s.index('com.apple.kec.corecrypto") == 0) {', block_start)
ins = ('\t    strcmp(getIdentifierCString(), "com.apple.kext.CoreTrust") == 0 ||' + chr(10) +
       '\t    strcmp(getIdentifierCString(), "com.apple.security.sandbox") == 0 ||' + chr(10) +
       '\t    strcmp(getIdentifierCString(), "com.apple.driver.AppleMobileFileIntegrity") == 0 ||' + chr(10))
s = s[:target] + ins + s[target:]
p.write_text(s)
print('start skip list extended (precise)')
# verify
s2 = p.read_text()
si2 = s2.index('OSKext::start(bool startDependenciesFlag)')
print(s2[si2:si2+900])