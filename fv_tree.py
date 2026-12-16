#!/usr/bin/env python3
import uefi_firmware, inspect
fd = open('/mnt/g/ios26/boot26_fd.bin','rb').read()
fw = uefi_firmware.AutoParser(fd).parse()
print('outer', type(fw).__name__, 'objects', len(fw.objects))
def walk(o, d=0, maxd=4):
    if d > maxd: return
    extra = ''
    if type(o).__name__ == 'FirmwareFile':
        extra = f' guid={getattr(o,"guid",None)} type={getattr(o,"type",None)}'
    if 'Section' in type(o).__name__:
        extra = f' type={getattr(o,"type",None)} len={len(getattr(o,"data",b"") or b"")}'
    print('  '*d + type(o).__name__ + extra)
    for c in getattr(o,'objects',[]) or []:
        walk(c, d+1, maxd)
walk(fw)
print('--- compressed section classes:', [n for n in dir(uefi_firmware.uefi) if 'Compress' in n])
cs = [n for n in dir(uefi_firmware.uefi) if 'Compress' in n]
for c in cs:
    cls = getattr(uefi_firmware.uefi, c)
    try: print(c, 'attrs', [a for a in dir(cls) if not a.startswith('_')][:20])
    except Exception: pass