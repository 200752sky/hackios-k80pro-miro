from pathlib import Path
p = Path('/home/g12233/miroboard-main/package/SourceStorage.cpp')
s = p.read_text()
old = '    native_source_storage_marker = "kext-load";' + chr(10) + '    OSReturn status = OSKextLoadKextWithIdentifier("com.apple.iokit.IOStorageFamily");'
new = ('    native_source_storage_marker = "apfs-load";' + chr(10) +
       '    OSReturn status = OSKextLoadKextWithIdentifier("com.apple.filesystems.apfs");' + chr(10) +
       '    if (status != kOSReturnSuccess)' + chr(10) +
       '        panic("SourceStorage: APFS preload failed %x", status);' + chr(10) +
       '    native_source_storage_marker = "kext-load";' + chr(10) +
       '    status = OSKextLoadKextWithIdentifier("com.apple.iokit.IOStorageFamily");')
assert old in s, 'kext load anchor missing'
s = s.replace(old, new, 1)
p.write_text(s)
print('apfs preload inserted before IOStorageFamily')