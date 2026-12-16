import re
p='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/compile_commands.json'
s=open(p).read()
i=s.find('arm_init.c')
print('pos',i)
chunk=s[max(0,i-6000):i+600]
m=re.findall(r'"command":\s*"((?:[^"\\]|\\.)*)"',s[max(0,i-6000):i+20000])
print('cmds found',len(m))
if m:
    c=m[0].encode().decode('unicode_escape')
    toks=c.split()
    print('num toks',len(toks))
    for t in toks:
        if any(k in t for k in ('arch','target','arm64','ptrauth','PAC','ptrauth')): print('TOK',t)
    print('first toks',toks[:8])