#!/usr/bin/env python3
import struct, lzma, os
G='/mnt/g/ios26'; M='/home/g12233/mu-silicium-miro'
fd=open(G+'/boot26_fixed_fd.bin','rb').read()
# locate LZMA section in file1
body=fd[0xe000+24:]
sec_size=struct.unpack_from('<I',body,0)[0]&0xFFFFFF
payload=body[0x18:sec_size]
inner=bytearray(lzma.decompress(payload))
print('inner len',len(inner))
# parse inner FV
base=8; fvlen=struct.unpack_from('<Q',inner,base+32)[0]; hdrlen=struct.unpack_from('<H',inner,base+48)[0]
off=base+hdrlen; files=[]
while off+24<base+fvlen:
    ftype=inner[off+18]
    if ftype==0xFF: break
    size=struct.unpack_from('<I',inner,off+20)[0]&0xFFFFFF; hsz=24
    if inner[off+19]&0x01: size=struct.unpack_from('<Q',inner,off+24)[0]; hsz=32
    files.append((off,size,ftype,hsz)); off=(off+size+7)&~7
print('files',len(files))
def guid_at(off):
    b=inner[off:off+16]
    return (f'{int.from_bytes(b[0:4],"little"):08X}-{int.from_bytes(b[4:6],"little"):04X}-{int.from_bytes(b[6:8],"little"):04X}-' + b[8:10].hex().upper() + '-' + b[10:16].hex().upper())
def sections(off,size,hsz):
    p=off+hsz; end=off+size; out=[]
    while p+4<=end:
        s=struct.unpack_from('<I',inner,p)[0]; ss=s&0xFFFFFF; st=(s>>24)&0xFF
        if ss<4 or p+ss>end: break
        out.append((st,p+4,ss-4)); p=(p+ss+3)&~3
    return out
miro={}
for f in os.listdir(G+'/device/miro_uefi_drivers'):
    if f.endswith('.efi'): miro[f[:-4].split('__')[-1].upper()]=open(G+'/device/miro_uefi_drivers/'+f,'rb').read()
targets={'UsbConfigDxe':'CD823A4D-7DEC-4531-AE5D-4134FA4127B8','UsbDeviceDxe':'3299A266-15F0-4346-8318-716336736D3E','UsbInitDxe':'0A134F0E-075E-40B3-9C63-3B3906804663','XhciDxe':'B7F50E91-A759-412C-ADE4-DCD03E7F7C28','UsbPwrCtrlDxe':'11FAED4C-B21F-4D88-8E48-C4C28A1E50DF','UsbfnDwc3Dxe':'94F8A6A7-DC34-4101-88C1-99179CCEAE83','DisplayDxe':'4138022F-06C7-4F79-9C94-7E33B511A4E7','MiroProgressDxe':'6A3C1F42-9B7E-4C1D-8E55-2C0B9D4A7F22'}
for off,size,ftype,hsz in files:
    g=guid_at(off)
    if g in targets.values():
        secs=sections(off,size,hsz)
        pe=next((s for s in secs if s[0]==0x10), None)
        nm=[k for k,v in targets.items() if v==g][0]
        if pe:
            data=bytes(inner[pe[1]:pe[1]+pe[2]])
            orig=miro.get(g)
            match = bool(orig) and data[:len(orig)]==orig
            print(f'{nm}: found off=0x{off:x} PE_len={len(data)} miro_prefix_match={match} miro_len={len(orig) if orig else None}')
        else:
            print(f'{nm}: found off=0x{off:x} NO PE32 sections={[(hex(s[0]),s[2]) for s in secs]}')