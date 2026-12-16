from pathlib import Path
p = Path('/home/g12233/miroboard-main/package/SourceStorage.cpp')
s = p.read_text()
old = 'extern "C" void native_source_storage_start(void)' + chr(10) + '{' + chr(10) + '    unsigned enabled = 0;'
new = ('extern "C" volatile uint32_t native_source_storage_enter;' + chr(10) +
       'extern "C" volatile uint32_t native_source_storage_step;' + chr(10) +
       'volatile uint32_t native_source_storage_enter;' + chr(10) +
       'volatile uint32_t native_source_storage_step;' + chr(10) + chr(10) +
       'extern "C" void native_source_storage_start(void)' + chr(10) + '{' + chr(10) +
       '    native_source_storage_enter = 1;' + chr(10) +
       '    unsigned enabled = 0;')
assert old in s, 'entry anchor'
s = s.replace(old, new, 1)
# step markers after each stage
s = s.replace('    attempted = true;', '    attempted = true;' + chr(10) + '    native_source_storage_step = 1;', 1)
s = s.replace('    const OSSymbol *name = OSSymbol::withCString("IOBlockStorageDevice");', '    native_source_storage_step = 2;' + chr(10) + '    const OSSymbol *name = OSSymbol::withCString("IOBlockStorageDevice");', 1)
s = s.replace('    // Authenticate policies before registering hardware-facing classes.', '    native_source_storage_step = 3;' + chr(10) + '    // Authenticate policies before registering hardware-facing classes.', 1)
s = s.replace('    status = OSKextLoadKextWithIdentifier("com.apple.filesystems.apfs");', '    native_source_storage_step = 4;' + chr(10) + '    status = OSKextLoadKextWithIdentifier("com.apple.filesystems.apfs");', 1)
s = s.replace('    OSDictionary *matching = IOService::serviceMatching("IOPlatformExpertDevice");', '    native_source_storage_step = 5;' + chr(10) + '    OSDictionary *matching = IOService::serviceMatching("IOPlatformExpertDevice");', 1)
s = s.replace('    storageDriver = native_ufs_source_create();', '    native_source_storage_step = 6;' + chr(10) + '    storageDriver = native_ufs_source_create();', 1)
s = s.replace('    printf("SourceStorage: UFS started through public IOStorageFamily interface\\n");', '    native_source_storage_step = 7;' + chr(10) + '    printf("SourceStorage: UFS started through public IOStorageFamily interface\\n");', 1)
p.write_text(s)
print('source storage step markers added')