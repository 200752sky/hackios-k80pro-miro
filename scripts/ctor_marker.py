from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSRuntime.cpp')
s = p.read_text()
# add extern marker + helper near top after includes; use anchor on 'typedef void (*structor_t)(void);'
a = 'typedef void (*structor_t)(void);'
assert a in s, 'structor typedef anchor'
ins = (a + chr(10) + chr(10) +
  'extern "C" volatile const char *native_source_storage_marker;' + chr(10) +
  'static void miro_ctor_stage(unsigned long long value)' + chr(10) +
  '{' + chr(10) +
  '    static char buf[24];' + chr(10) +
  '    char *p = buf;' + chr(10) +
  '    const char *pre = "k:ctor";' + chr(10) +
  '    while (*pre) *p++ = *pre++;' + chr(10) +
  '    for (int sh = 28; sh >= 0; sh -= 4) {' + chr(10) +
  '        int d = (int)((value >> sh) & 0xfu);' + chr(10) +
  '        *p++ = (char)(d < 10 ? (\'0\' + d) : (\'a\' + d - 10));' + chr(10) +
  '    }' + chr(10) +
  '    *p = 0;' + chr(10) +
  '    native_source_storage_marker = buf;' + chr(10) +
  '}' + chr(10))
s = s.replace(a, ins, 1)
# marker before calling constructor
b = '\t\t\t\t(*structor)();'
assert b in s, 'structor call anchor'
s = s.replace(b, '\t\t\t\tmiro_ctor_stage((unsigned long long)value);' + chr(10) + b, 1)
p.write_text(s)
print('constructor address marker added')