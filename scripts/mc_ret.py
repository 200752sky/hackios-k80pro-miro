from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSMetaClass.cpp')
s = p.read_text()
anchor = 'static void miro_mc_stage(const char *st) { if (native_source_storage_marker) native_source_storage_marker = st; }'
assert anchor in s, 'mc helper anchor'
helper2 = (chr(10) + 'static void miro_mc_ret(void)' + chr(10) + '{' + chr(10) +
  '    static char buf[32];' + chr(10) +
  '    unsigned long long ra = (unsigned long long)(uintptr_t)__builtin_return_address(0);' + chr(10) +
  '    char *q = buf;' + chr(10) +
  '    const char *pre = "k:ret";' + chr(10) +
  '    while (*pre) *q++ = *pre++;' + chr(10) +
  '    for (int sh = 28; sh >= 0; sh -= 4) {' + chr(10) +
  '        int d = (int)((ra >> sh) & 0xfu);' + chr(10) +
  '        *q++ = (char)(d < 10 ? (\'0\' + d) : (\'a\' + d - 10));' + chr(10) +
  '    }' + chr(10) +
  '    *q = 0;' + chr(10) +
  '    if (native_source_storage_marker) native_source_storage_marker = buf;' + chr(10) + '}' + chr(10))
if 'miro_mc_ret' not in s:
    s = s.replace(anchor, anchor + helper2, 1)
# call it after k:mc-d marker
d = '\tmiro_mc_stage("k:mc-d");'
assert d in s, 'mc-d marker anchor'
if 'miro_mc_ret();' not in s:
    s = s.replace(d, d + chr(10) + '\tmiro_mc_ret();', 1)
p.write_text(s)
print('return-address marker added')