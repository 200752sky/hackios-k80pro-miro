from pathlib import Path
f=Path('/home/g12233/xnu-k90-first/makedefs/MakeInc.def')
s=f.read_text()
old='''ifneq ($(CURRENT_MACHINE_CONFIG),NONE)' + chr(10) + '''        LDFLAGS_KERNEL_ONLY += -rdynamic -Wl,-force_load,$(KDKROOT)/System/Library/KernelSupport/lib$(CURRENT_MACHINE_CONFIG).os.$(CURRENT_KERNEL_CONFIG).a''' + chr(10) + 'endif'
new='''KERNEL_SUPPORT_ARCHIVE = $(KDKROOT)/System/Library/KernelSupport/lib$(CURRENT_MACHINE_CONFIG).os.$(CURRENT_KERNEL_CONFIG).a''' + chr(10) + '''ifneq ($(CURRENT_MACHINE_CONFIG),NONE)' + chr(10) + '''ifneq ($(wildcard $(KERNEL_SUPPORT_ARCHIVE)),)' + chr(10) + '''        LDFLAGS_KERNEL_ONLY += -rdynamic -Wl,-force_load,$(KERNEL_SUPPORT_ARCHIVE)''' + chr(10) + 'endif' + chr(10) + 'endif'
if old in s:
    s=s.replace(old,new,1); f.write_text(s); print('optional kernel support archive applied')
else:
    print('anchor not found'); print(s[s.find('LDFLAGS_KERNEL_ONLY')-200:s.find('LDFLAGS_KERNEL_ONLY')+400])