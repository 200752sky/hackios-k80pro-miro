import uefi_firmware
blob = open('/mnt/g/ios26/device/uefi_a_extract/loads.bin','rb').read()
fw = uefi_firmware.AutoParser(blob).parse()
count = [0]
def walk(o, d=0):
    if d > 4 or count[0] > 40: return
    count[0] += 1
    print('  '*d, type(o).__name__, 'type=', getattr(o,'type',None), 'name=', getattr(o,'name',None), 'nobj=', len(getattr(o,'objects',[]) or []))
    for c in (getattr(o,'objects',[]) or [])[:3] if d < 2 else (getattr(o,'objects',[]) or []):
        walk(c, d+1)
walk(fw)