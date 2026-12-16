from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSKext.cpp')
s = p.read_text()
si = s.index('OSKext::start(bool startDependenciesFlag)')
# marker at top of dependency loop (after NULL check)
a = s.index('\t\tif (!dependency->isStarted()) {', si)
ins1 = ('\t\tif (strcmp(getIdentifierCString(), "com.apple.iokit.IOStorageFamily") == 0) {' + chr(10) +
        '\t\t\tnative_source_storage_marker = dependency->getIdentifierCString();' + chr(10) +
        '\t\t}' + chr(10))
if 'if (!dependency->isStarted()) {' in s[si:si+8000]:
    s = s[:a] + ins1 + s[a:]
# marker after loop
b = s.index('\tOSKextLog(this,', a)
ins2 = ('\tmiro_kext_stage(getIdentifierCString(), "k:post-deps");' + chr(10))
if 'k:post-deps' not in s:
    s = s[:b] + ins2 + s[b:]
# marker after startfunc assignment
c = s.index('\tstartfunc = kmod_info->start;', si)
ins3 = ('\tmiro_kext_stage(getIdentifierCString(), "k:pre-call");' + chr(10))
if 'k:pre-call' not in s:
    s = s[:c] + ins3 + s[c:]
p.write_text(s)
print('finer start markers added')