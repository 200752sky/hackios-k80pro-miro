from pathlib import Path
f=Path('/home/g12233/xnu-k90-first/makedefs/MakeInc.def')
lines=f.read_text().split(chr(10))
out=[]; i=0; done=False
while i < len(lines):
    l=lines[i]
    if (not done) and 'lib$(CURRENT_MACHINE_CONFIG).os.' in l and 'KERNEL_SUPPORT_ARCHIVE' not in l:
        # find preceding ifneq and following endif
        if out and out[-1].startswith('ifneq ($(CURRENT_MACHINE_CONFIG),NONE)'):
            out.pop()
        j=i+1
        if j<len(lines) and lines[j].strip()=='endif': j+=1
        out.extend([
            'KERNEL_SUPPORT_ARCHIVE = $(KDKROOT)/System/Library/KernelSupport/lib$(CURRENT_MACHINE_CONFIG).os.$(CURRENT_KERNEL_CONFIG).a',
            'ifneq ($(CURRENT_MACHINE_CONFIG),NONE)',
            'ifneq ($(wildcard $(KERNEL_SUPPORT_ARCHIVE)),)',
            '        LDFLAGS_KERNEL_ONLY += -rdynamic -Wl,-force_load,$(KERNEL_SUPPORT_ARCHIVE)',
            'endif',
            'endif'])
        i=j; done=True; continue
    out.append(l); i+=1
f.write_text(chr(10).join(out))
print('patched', done)
r=[l for l in out if 'KERNEL_SUPPORT_ARCHIVE' in l or 'lib$(CURRENT_MACHINE_CONFIG).os.' in l]
print(chr(10).join(r))