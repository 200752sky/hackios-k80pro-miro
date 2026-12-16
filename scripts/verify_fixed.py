#!/usr/bin/env python3
import struct, lzma, uefi_firmware
G='/mnt/g/ios26'
fd=open(G+'/boot26_fixed_fd.bin','rb').read()
fw=uefi_firmware.AutoParser(fd).parse()
rows=[]
def walk(o):
    d=getattr(o,'data',None)
    if isinstance(d,(bytes,bytearray)) and d[:2]==b'MZ':
        g=getattr(o,'guid',None)
        rows.append((g, len(d)))
    for c in getattr(o,'objects',[]) or []: walk(c)
walk(fw)
def gs(b):
    return (f'{int.from_bytes(b[0:4],"little"):08X}-{int.from_bytes(b[4:6],"little"):04X}-{int.from_bytes(b[6:8],"little"):04X}-' + b[8:10].hex().upper() + '-' + b[10:16].hex().upper()) if b else None
guids={gs(g) for g,_ in rows}
for name,g in [('DisplayDxe','4138022F-06C7-4F79-9C94-7E33B511A4E7'),('MiroProgressDxe','6A3C1F42-9B7E-4C1D-8E55-2C0B9D4A7F22')]:
    print(name, 'present:', g in guids)
print('total PE32', len(rows))
# check USB driver guids replaced by comparing with miro originals
import os
MD=G+'/device/miro_uefi_drivers'
miro={}
for f in os.listdir(MD):
    if f.endswith('.efi'): miro[f[:-4].split('__')[-1].upper()]=open(MD+'/'+f,'rb').read()
usb=[('UsbConfigDxe','CD823A4D-7DEC-4531-AE5D-4134FA4127B8'),('UsbDeviceDxe','3299A266-15F0-4346-8318-716336736D3E'),('UsbInitDxe','0A134F0E-075E-40B3-9C63-3B3906804663'),('XhciDxe','B7F50E91-A759-412C-ADE4-DCD03E7F7C28'),('UsbPwrCtrlDxe','11FAED4C-B21F-4D88-8E48-C4C28A1E50DF'),('UsbfnDwc3Dxe','94F8A6A7-DC34-4101-88C1-99179CCEAE83')]
for nm,g in usb:
    hit=any(gs(gg)==g and d==miro.get(g,b'') for gg,d in rows)
    print(f'{nm}: miro-original applied = {hit}')