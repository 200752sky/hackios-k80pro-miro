from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libkern/c++/OSKext.cpp')
s = p.read_text()
# A) ignore unresolved dependencies
old_a = ('\tif (!resolveDependencies()) {' + chr(10) +
         '\t\t// xxx - check resolveDependencies() for log msg' + chr(10) +
         '\t\tOSKextLog(this,' + chr(10) +
         '\t\t    kOSKextLogErrorLevel |' + chr(10) +
         '\t\t    kOSKextLogLoadFlag | kOSKextLogDependenciesFlag,' + chr(10) +
         '\t\t    "Can\'t load kext %s - failed to resolve library dependencies.",' + chr(10) +
         '\t\t    getIdentifierCString());' + chr(10) +
         '\t\tresult = kOSKextReturnDependencies;' + chr(10) +
         '\t\tgoto finish;' + chr(10) +
         '\t}')
new_a = ('\tif (!resolveDependencies()) {' + chr(10) +
         '\t\t/* miro bring-up: the platform has no SEP/IMG4 environment, so some' + chr(10) +
         '\t\t * declared dependencies cannot be resolved; keep loading anyway. */' + chr(10) +
         '\t\tOSKextLog(this,' + chr(10) +
         '\t\t    kOSKextLogErrorLevel |' + chr(10) +
         '\t\t    kOSKextLogLoadFlag | kOSKextLogDependenciesFlag,' + chr(10) +
         '\t\t    "miro: ignoring unresolved library dependencies of %s.",' + chr(10) +
         '\t\t    getIdentifierCString());' + chr(10) +
         '\t}')
assert old_a in s, 'A anchor missing'
s = s.replace(old_a, new_a, 1)
# B) skip AppleImage4 dependency and tolerate dependency load failures
anchor_b = ('\t\t/* Dependencies must be started accorting to the opt,' + chr(10) +
            '\t\t * but not given the personality names of the main kext.' + chr(10) +
            '\t\t */')
assert anchor_b in s, 'B anchor missing'
add_b = ('\t\t/* miro bring-up: no SEP/IMG4 hardware; never start AppleImage4. */' + chr(10) +
         '\t\tif (strcmp(dependency->getIdentifierCString(),' + chr(10) +
         '\t\t    "com.apple.security.AppleImage4") == 0) {' + chr(10) +
         '\t\t\tOSKextLog(this, kOSKextLogErrorLevel | kOSKextLogLoadFlag,' + chr(10) +
         '\t\t\t    "miro: skipping dependency %s (no IMG4 environment)",' + chr(10) +
         '\t\t\t    dependency->getIdentifierCString());' + chr(10) +
         '\t\t\tcontinue;' + chr(10) +
         '\t\t}' + chr(10) + chr(10) + anchor_b)
s = s.replace(anchor_b, add_b, 1)
old_fail = ('\t\t\tOSKext::removeKext(dependency,' + chr(10) +
            '\t\t\t    /* terminateService/removePersonalities */ true);' + chr(10) +
            '\t\t\tresult = kOSKextReturnDependencyLoadError;' + chr(10) + chr(10) +
            '\t\t\tgoto finish;' + chr(10) +
            '\t\t}')
new_fail = ('\t\t\tOSKext::removeKext(dependency,' + chr(10) +
            '\t\t\t    /* terminateService/removePersonalities */ true);' + chr(10) +
            '\t\t\t/* miro bring-up: tolerate dependency start failures. */' + chr(10) +
            '\t\t\tresult = kOSReturnSuccess;' + chr(10) +
            '\t\t\tcontinue;' + chr(10) +
            '\t\t}')
assert old_fail in s, 'fail block missing'
s = s.replace(old_fail, new_fail, 1)
p.write_text(s)
print('OSKext bring-up dependency tolerance applied')