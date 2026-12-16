from pathlib import Path
p = Path('/home/g12233/miroboard-main/package/SourceStorage.cpp')
s = p.read_text()
anchor = 'extern "C" volatile uint32_t native_source_storage_enter;'
assert anchor in s
s = s.replace(anchor, 'extern "C" volatile const char *native_source_storage_marker;' + chr(10) + 'volatile const char *native_source_storage_marker;' + chr(10) + anchor, 1)
reps = [
 ('    native_source_storage_enter = 1;', '    native_source_storage_enter = 1;' + chr(10) + '    native_source_storage_marker = "entry";'),
 ('    attempted = true;', '    attempted = true;' + chr(10) + '    native_source_storage_marker = "gate";'),
 ('    OSReturn status = OSKextLoadKextWithIdentifier("com.apple.iokit.IOStorageFamily");', '    native_source_storage_marker = "kext-load";' + chr(10) + '    OSReturn status = OSKextLoadKextWithIdentifier("com.apple.iokit.IOStorageFamily");'),
 ('    const OSSymbol *name = OSSymbol::withCString("IOBlockStorageDevice");', '    native_source_storage_marker = "kext-ok";' + chr(10) + '    const OSSymbol *name = OSSymbol::withCString("IOBlockStorageDevice");'),
 ('    // Authenticate policies before registering hardware-facing classes.', '    native_source_storage_marker = "base-ok";' + chr(10) + '    // Authenticate policies before registering hardware-facing classes.'),
 ('    status = OSKextLoadKextWithIdentifier("com.apple.filesystems.apfs");', '    native_source_storage_marker = "policy-ok";' + chr(10) + '    status = OSKextLoadKextWithIdentifier("com.apple.filesystems.apfs");'),
 ('    OSDictionary *matching = IOService::serviceMatching("IOPlatformExpertDevice");', '    native_source_storage_marker = "apfs-ok";' + chr(10) + '    OSDictionary *matching = IOService::serviceMatching("IOPlatformExpertDevice");'),
 ('    storageDriver = native_ufs_source_create();', '    native_source_storage_marker = "pe-ok";' + chr(10) + '    storageDriver = native_ufs_source_create();'),
 ('    printf("SourceStorage: UFS started through public IOStorageFamily interface\\n");', '    native_source_storage_marker = "ufs-started";' + chr(10) + '    printf("SourceStorage: UFS started through public IOStorageFamily interface\\n");'),
]
for old, new in reps:
    assert old in s, old[:40]
    s = s.replace(old, new, 1)
p.write_text(s)
print('marker global added')