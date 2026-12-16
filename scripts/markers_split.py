from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSKext.cpp')
s = p.read_text()
# rename first (load) occurrence to k:load-deps
first = s.index('k:start-deps')
s = s[:first] + 'k:load-deps' + s[first+len('k:start-deps'):]
# rename remaining start occurrence to k:start-deps2
second = s.index('k:start-deps')
s = s[:second] + 'k:start-deps2' + s[second+len('k:start-deps'):]
p.write_text(s)
print('markers disambiguated')