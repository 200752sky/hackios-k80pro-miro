import uefi_firmware
blob = open('/mnt/g/ios26/device/uefi_a_extract/loads.bin','rb').read()
p = uefi_firmware.AutoParser(blob)
fw = p.parse()
print('fw type', type(fw), 'attrs', [a for a in dir(fw) if not a.startswith('_')][:30])
print('objects?', hasattr(fw,'objects'))
try:
    objs = fw.objects
    print('objects n', len(objs))
    for o in objs[:5]:
        print('  obj', type(o).__name__, [a for a in dir(o) if not a.startswith('_')][:12])
except Exception as e:
    print('objects err', e)