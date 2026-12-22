import uefi_firmware, inspect
blob = open('/mnt/g/ios26/device/uefi_a_extract/loads.bin','rb').read()
fw = uefi_firmware.AutoParser(blob).parse()
ffs = fw.objects[0]  # FirmwareFileSystem
files = getattr(ffs, 'objects', [])
print('files', len(files))
f = files[0]
print('file attrs', [a for a in dir(f) if not a.startswith('_')][:40])
print('name', getattr(f,'name',None), 'guid', getattr(f,'guid',None), 'type', getattr(f,'type',None))
ch = getattr(f, 'objects', [])
print('sections', len(ch))
for c in ch[:6]:
    print(' sec type', getattr(c,'type',None), 'name', getattr(c,'name',None), 'len', len(getattr(c,'data',b'') or b''))
print('--- classes'); print([n for n in dir(uefi_firmware.uefi) if 'Section' in n or 'File' in n][:20])