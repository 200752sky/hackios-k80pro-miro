from pathlib import Path
# 1) OSKext::start skip for AppleImage4
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSKext.cpp')
s = p.read_text()
anchor = '\tvoid                              * kmodStartData = NULL;'
assert anchor in s, 'start anchor missing'
add = (anchor + chr(10) +
       '\t/* miro bring-up: no SEP/IMG4 environment; never execute AppleImage4 start code. */' + chr(10) +
       '\tif (strcmp(getIdentifierCString(), "com.apple.security.AppleImage4") == 0) {' + chr(10) +
       '\t\tOSKextLog(this, kOSKextLogErrorLevel | kOSKextLogLoadFlag,' + chr(10) +
       '\t\t    "miro: skipping start of %s", getIdentifierCString());' + chr(10) +
       '\t\tresult = kOSReturnSuccess;' + chr(10) +
       '\t\tgoto finish;' + chr(10) +
       '\t}')
s = s.replace(anchor, add, 1)
p.write_text(s)
print('OSKext start skip added')
# 2) strip AppleImage4 personalities in prelink metadata
q = Path('/home/g12233/UniXNU-main/kits/XnuPrelink/fileset_emit.py')
t = q.read_text()
anchor2 = "        if roots and entry['CFBundleIdentifier'] not in roots and entry.pop('IOKitPersonalities', None):"
assert anchor2 in t, 'personalities anchor missing'
add2 = ("        # miro: AppleImage4 has no IMG4 environment; never publish its personalities." + chr(10) +
        "        if entry['CFBundleIdentifier'] == 'com.apple.security.AppleImage4':" + chr(10) +
        "            entry.pop('IOKitPersonalities', None)" + chr(10) + anchor2)
t = t.replace(anchor2, add2, 1)
q.write_text(t)
print('AppleImage4 personalities stripped')