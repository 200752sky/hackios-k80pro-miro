from pathlib import Path
p = Path('/home/g12233/miroboard-main/package/SourceStorage.cpp')
s = p.read_text()
# remove panic diagnostic, restore gate
bad = ('    unsigned enabled = 0;' + chr(10) +
       '    int parsed = PE_parse_boot_argn("native-source-storage", &enabled, sizeof(enabled));' + chr(10) +
       '    panic("SRCSTOR e=%u parsed=%d enabled=%u attempted=%u", native_source_storage_enter, parsed, enabled, attempted ? 1 : 0);' + chr(10) +
       '    if (!parsed || enabled != 1 || attempted)' + chr(10) +
       '        return;')
good = ('    unsigned enabled = 0;' + chr(10) +
       '    if (!PE_parse_boot_argn("native-source-storage", &enabled, sizeof(enabled)) || enabled != 1 || attempted)' + chr(10) +
       '        return;')
assert bad in s, 'panic block missing'
s = s.replace(bad, good, 1)
# declare iotest
anchor = 'extern "C" volatile uint32_t native_ufs_root_step;'
assert anchor in s
s = s.replace(anchor, 'extern "C" void boot_progress_iotest(const char *);' + chr(10) + anchor, 1)
# add markers
reps = [
 ('    attempted = true;', '    attempted = true;' + chr(10) + '    boot_progress_iotest("SRCSTOR 1 gate");'),
 ('    OSReturn status = OSKextLoadKextWithIdentifier("com.apple.iokit.IOStorageFamily");', '    boot_progress_iotest("SRCSTOR 2 kext");' + chr(10) + '    OSReturn status = OSKextLoadKextWithIdentifier("com.apple.iokit.IOStorageFamily");'),
 ('    const OSSymbol *name = OSSymbol::withCString("IOBlockStorageDevice");', '    boot_progress_iotest("SRCSTOR 3 kext ok");' + chr(10) + '    const OSSymbol *name = OSSymbol::withCString("IOBlockStorageDevice");'),
 ('    // Authenticate policies before registering hardware-facing classes.', '    boot_progress_iotest("SRCSTOR 4 base ok");' + chr(10) + '    // Authenticate policies before registering hardware-facing classes.'),
 ('    status = OSKextLoadKextWithIdentifier("com.apple.filesystems.apfs");', '    boot_progress_iotest("SRCSTOR 5 policy ok");' + chr(10) + '    status = OSKextLoadKextWithIdentifier("com.apple.filesystems.apfs");'),
 ('    OSDictionary *matching = IOService::serviceMatching("IOPlatformExpertDevice");', '    boot_progress_iotest("SRCSTOR 6 apfs ok");' + chr(10) + '    OSDictionary *matching = IOService::serviceMatching("IOPlatformExpertDevice");'),
 ('    storageDriver = native_ufs_source_create();', '    boot_progress_iotest("SRCSTOR 7 pe ok");' + chr(10) + '    storageDriver = native_ufs_source_create();'),
 ('    printf("SourceStorage: UFS started through public IOStorageFamily interface\\n");', '    boot_progress_iotest("SRCSTOR 8 ufs started");' + chr(10) + '    printf("SourceStorage: UFS started through public IOStorageFamily interface\\n");'),
]
for old, new in reps:
    assert old in s, old[:50]
    s = s.replace(old, new, 1)
p.write_text(s)
print('iotest markers inserted')