from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSKext.cpp')
s = p.read_text()
si = s.index('OSKext::start(bool startDependenciesFlag)')
anchor = s.index('\t\tresult = dependency->start(', si)
ins = ('\t\tif (strcmp(getIdentifierCString(), "com.apple.iokit.IOStorageFamily") == 0) {' + chr(10) +
       '\t\t\tnative_source_storage_marker = dependency->getIdentifierCString();' + chr(10) +
       '\t\t}' + chr(10))
assert anchor > si, 'dep start call anchor'
# check whether already present nearby
seg = s[anchor-600:anchor]
if 'native_source_storage_marker = dependency->getIdentifierCString();' not in s:
    s = s[:anchor] + ins + s[anchor:]
    p.write_text(s)
    print('dependency name marker added')
else:
    print('already present')