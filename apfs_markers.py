from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSKext.cpp')
s = p.read_text()
# helper definition after includes: insert after first '#define' block? use anchor on 'OSKext::OSKext()' constructor? simplest: before 'OSKext::load(' definition
anchor = 'OSReturn' + chr(10) + 'OSKext::load('
assert anchor in s, 'load def anchor'
helper = ('extern "C" volatile const char *native_source_storage_marker;' + chr(10) +
          'static void miro_kext_stage(const char *id, const char *stage)' + chr(10) +
          '{' + chr(10) +
          '    if (native_source_storage_marker && strcmp(id, "com.apple.filesystems.apfs") == 0) {' + chr(10) +
          '        native_source_storage_marker = stage;' + chr(10) +
          '    }' + chr(10) +
          '}' + chr(10) + chr(10))
s = s.replace(anchor, helper + anchor, 1)
# markers inside load
m1 = '\tOSKextLog(this,' + chr(10) + '\t    kOSKextLogProgressLevel | kOSKextLogLoadFlag,' + chr(10) + '\t    "Loading kext %s.",' + chr(10) + '\t    getIdentifierCString());'
assert m1 in s, 'loading kext log anchor'
s = s.replace(m1, m1 + chr(10) + '\tmiro_kext_stage(getIdentifierCString(), "apfs:load-entry");', 1)
s = s.replace('\tif (!resolveDependencies()) {', '\tmiro_kext_stage(getIdentifierCString(), "apfs:resolve");' + chr(10) + '\tif (!resolveDependencies()) {', 1)
# after resolve block closing: marker after tolerate block; anchor '\t/* If we are excluding just the kext being loaded now'
a2 = '\t/* If we are excluding just the kext being loaded now (and not its dependencies),'
assert a2 in s, 'exclude comment anchor'
s = s.replace(a2, '\tmiro_kext_stage(getIdentifierCString(), "apfs:resolved");' + chr(10) + a2, 1)
a3 = '\tresult = loadExecutable();'
assert a3 in s, 'loadExecutable anchor'
s = s.replace(a3, '\tmiro_kext_stage(getIdentifierCString(), "apfs:deps-done");' + chr(10) + a3, 1)
# after loadExecutable success check: anchor next line '\tif (result != KERN_SUCCESS) {'
a4 = '\tif (result != KERN_SUCCESS) {' + chr(10) + '\t\tgoto finish;' + chr(10) + '\t}'
assert a4 in s, 'loadExec failure anchor'
s = s.replace(a4, a4 + chr(10) + '\tmiro_kext_stage(getIdentifierCString(), "apfs:exec-done");', 1)
# start marker in OSKext::start
a5 = '\tif (isStarted() || isInterface() || isKernelComponent()) {'
assert a5 in s, 'start anchor'
s = s.replace(a5, '\tmiro_kext_stage(getIdentifierCString(), "apfs:start-entry");' + chr(10) + a5, 1)
p.write_text(s)
print('apfs kext stage markers added')