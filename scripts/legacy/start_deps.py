from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSKext.cpp')
s = p.read_text()
old = '\t    strcmp(getIdentifierCString(), "com.apple.kec.corecrypto") == 0) {'
new = ('\t    strcmp(getIdentifierCString(), "com.apple.kec.corecrypto") == 0 ||' + chr(10) +
       '\t    strcmp(getIdentifierCString(), "com.apple.kext.CoreTrust") == 0 ||' + chr(10) +
       '\t    strcmp(getIdentifierCString(), "com.apple.security.sandbox") == 0 ||' + chr(10) +
       '\t    strcmp(getIdentifierCString(), "com.apple.driver.AppleMobileFileIntegrity") == 0) {')
assert old in s, 'start skip anchor corecrypto'
s = s.replace(old, new, 1)
# add a start-deps marker before the dependency-start loop in OSKext::start
a = '\tcount = getNumDependencies();' + chr(10) + '\tfor (i = 0; i < count; i++) {' + chr(10) + '\t\tOSKext * dependency = OSDynamicCast(OSKext,'
assert a in s, 'start deps loop anchor'
s = s.replace(a, '\tmiro_kext_stage(getIdentifierCString(), "k:start-deps");' + chr(10) + a, 1)
p.write_text(s)
print('start skip list extended and start-deps marker added')