from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/libsa/bootstrap.cpp')
s = p.read_text()
anchor = 'KLDBootstrap::loadSecurityExtensions(void)' + chr(10) + '{' + chr(10)
assert anchor in s, 'loadSecurityExtensions anchor missing'
ins = ('    /* miro bring-up: there is no SEP/IMG4 environment and no MACF userland; loading' + chr(10) +
       '     * AppleImage4/CoreTrust/sandbox security extensions hangs the boot. Skip them all. */' + chr(10) +
       '    return;' + chr(10))
s = s.replace(anchor, anchor + ins, 1)
p.write_text(s)
print('security extension loading skipped')