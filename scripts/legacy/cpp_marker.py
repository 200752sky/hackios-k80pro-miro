from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSKext.cpp')
s = p.read_text()
# marker before 'calling module start function' log
a = s.index('"Kext %s calling module start function.",')
b = s.index('\tflags.starting = 1;')
ins1 = ('\tmiro_kext_stage(getIdentifierCString(), "k:log-start");' + chr(10))
if 'k:log-start' not in s:
    s = s[:b] + ins1 + s[b:]
# marker before OSRuntimeInitializeCPP
c = s.index('\tresult = OSRuntimeInitializeCPP(this);')
ins2 = ('\tmiro_kext_stage(getIdentifierCString(), "k:cpp-init");' + chr(10))
if 'k:cpp-init' not in s:
    s = s[:c] + ins2 + s[c:]
# marker after CPP init success check (right after 'if (result == KERN_SUCCESS) {')
d = s.index('\tif (result == KERN_SUCCESS) {', c)
ins3 = ('\tmiro_kext_stage(getIdentifierCString(), "k:cpp-ok");' + chr(10))
if 'k:cpp-ok' not in s:
    s = s[:d+len('\tif (result == KERN_SUCCESS) {'+chr(10))] + ins3 + s[d+len('\tif (result == KERN_SUCCESS) {'+chr(10)):]
p.write_text(s)
print('cpp init markers added')