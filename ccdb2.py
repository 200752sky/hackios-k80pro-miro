p='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/compile_commands.json'
s=open(p).read()
i=s.find('arm_init.c')
print(repr(s[max(0,i-400):i+400]))