from pathlib import Path
P=Path('/home/g12233/mu-silicium-miro/Platforms/Xiaomi/miroPkg')
fdf=P/'miro.fdf'
s=fdf.read_text()
if 'FV = FVMAIN_COMPACT' in s:
    s=s.replace('FV = FVMAIN_COMPACT','FV = FVMAIN',1)
    fdf.write_text(s)
    print('FD now uses uncompressed FVMAIN')
inc=P/'Include/DXE.inc'
lines=inc.read_text(errors='replace').split(chr(10))
keep=[]
for l in lines:
    t=l.strip()
    if t.startswith('INF '):
        low=t.lower()
        if ('display' in low) or ('usb' in low) or ('xhci' in low):
            keep.append(l)
    else:
        keep.append(l)
inc.write_text(chr(10).join(keep)+chr(10))
print('DXE.inc trimmed to', sum(1 for x in keep if x.strip().startswith('INF ')), 'INF lines')