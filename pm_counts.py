from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSMetaClass.cpp')
s = p.read_text()
a = ('\tif (!sStalled || loadHandle != sStalled) {' + chr(10) +
     '\t\tresult = kOSMetaClassInternal;' + chr(10) +
     '\t\tgoto finish;' + chr(10) +
     '\t}' + chr(10))
assert a in s, 'postModLoad precheck anchor'
ins = (a + chr(10) +
  '\t{' + chr(10) +
  '\t\tstatic char pbuf[40];' + chr(10) +
  '\t\tunsigned nullAt = 0xffffu;' + chr(10) +
  '\t\tfor (unsigned pi = 0; pi < sStalled->count; pi++) {' + chr(10) +
  '\t\t\tif (!sStalled->classes[pi]) { nullAt = pi; break; }' + chr(10) +
  '\t\t}' + chr(10) +
  '\t\tchar *q = pbuf; const char *pre = "k:pm";' + chr(10) +
  '\t\twhile (*pre) *q++ = *pre++;' + chr(10) +
  '\t\tfor (int sh = 28; sh >= 0; sh -= 4) { int d = (int)((sStalled->count >> sh) & 0xfu); *q++ = (char)(d < 10 ? (\'0\'+d) : (\'a\'+d-10)); }' + chr(10) +
  '\t\t*q++ = \'-\';' + chr(10) +
  '\t\tfor (int sh = 12; sh >= 0; sh -= 4) { int d = (int)((nullAt >> sh) & 0xfu); *q++ = (char)(d < 10 ? (\'0\'+d) : (\'a\'+d-10)); }' + chr(10) +
  '\t\t*q = 0;' + chr(10) +
  '\t\tif (native_source_storage_marker) native_source_storage_marker = pbuf;' + chr(10) +
  '\t}' + chr(10))
if 'k:pm' not in s:
    s = s.replace(a, ins, 1)
p.write_text(s)
print('postModLoad count/null marker added')