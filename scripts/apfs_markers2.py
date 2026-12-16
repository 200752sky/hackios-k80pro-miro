from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSKext.cpp')
s = p.read_text()
a2 = '\t/* If we are excluding just the kext being loaded now (and not its'
assert a2 in s, 'a2'
if 'apfs:resolved' not in s:
    s = s.replace(a2, '\tmiro_kext_stage(getIdentifierCString(), "apfs:resolved");' + chr(10) + a2, 1)
a3 = '\tresult = loadExecutable();'
assert a3 in s, 'a3'
if 'apfs:deps-done' not in s:
    s = s.replace(a3, '\tmiro_kext_stage(getIdentifierCString(), "apfs:deps-done");' + chr(10) + a3, 1)
# after loadExecutable failure check
idx = s.index(a3)
seg = s[idx:idx+400]
print('seg:', repr(seg[:260]))
a4 = '\tif (result != KERN_SUCCESS) {' + chr(10) + '\t\tgoto finish;' + chr(10) + '\t}'
if a4 in s and 'apfs:exec-done' not in s:
    s = s.replace(a4, a4 + chr(10) + '\tmiro_kext_stage(getIdentifierCString(), "apfs:exec-done");', 1)
a5 = '\tif (isStarted() || isInterface() || isKernelComponent()) {'
assert a5 in s, 'a5'
if 'apfs:start-entry' not in s:
    s = s.replace(a5, '\tmiro_kext_stage(getIdentifierCString(), "apfs:start-entry");' + chr(10) + a5, 1)
p.write_text(s)
print('remaining markers applied')