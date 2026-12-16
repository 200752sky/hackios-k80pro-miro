from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSMetaClass.cpp')
s = p.read_text()
anchor = 'OSMetaClass::OSMetaClass(' + chr(10) + '\tconst char        * inClassName,' + chr(10) + '\tconst OSMetaClass * inSuperClass,' + chr(10) + '\tunsigned int        inClassSize)' + chr(10) + '{' + chr(10)
assert anchor in s, 'ctor head anchor'
ins_head = ('extern "C" volatile const char *native_source_storage_marker;' + chr(10) +
            'static void miro_mc_stage(const char *st) { if (native_source_storage_marker) native_source_storage_marker = st; }' + chr(10))
if 'miro_mc_stage' not in s:
    s = s.replace(anchor, ins_head + chr(10) + anchor, 1)
# markers inside ctor
a = '\tinstanceCount = 0;' + chr(10) + '\tclassSize = inClassSize;' + chr(10) + '\tsuperClassLink = inSuperClass;' + chr(10) + chr(10) + '\treserved = IOMallocType(ExpansionData);'
assert a in s, 'ctor body anchor'
body = ('\tinstanceCount = 0;' + chr(10) + '\tclassSize = inClassSize;' + chr(10) + '\tsuperClassLink = inSuperClass;' + chr(10) + chr(10) +
        '\tmiro_mc_stage("k:mc-a");' + chr(10) +
        '\treserved = IOMallocType(ExpansionData);' + chr(10) +
        '\tmiro_mc_stage("k:mc-b");')
s = s.replace(a, body, 1)
c = '\tclassName = (const OSSymbol *)inClassName;'
assert c in s, 'className anchor'
s = s.replace(c, c + chr(10) + '\tmiro_mc_stage("k:mc-c");', 1)
# find end of ctor: the line '}' before 'OSMetaClass::OSMetaClass(' second def? use next occurrence of ctor def anchor
idx2 = s.index('OSMetaClass::OSMetaClass(' + chr(10) + '\tconst char        * inClassName,' + chr(10) + '\tconst OSMetaClass * inSuperClass,' + chr(10) + '\tunsigned int        inClassSize,' , s.index('miro_mc_stage'))
endmark = s.rindex('}', 0, idx2)
s = s[:endmark] + '\tmiro_mc_stage("k:mc-d");' + chr(10) + s[endmark:]
p.write_text(s)
print('OSMetaClass ctor markers added')