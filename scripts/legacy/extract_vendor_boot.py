import struct, os
p='/mnt/g/迅雷下载/K80 Pro 4.0.3.0[73823]/images/vendor_boot.img'
d=open(p,'rb').read()
print('size',len(d))
magic=struct.unpack('<Q',d[:8])[0]
page=struct.unpack('<I',d[12:16])[0]
version=struct.unpack('<I',d[8:12])[0]
vendor_ramdisk_size=struct.unpack('<I',d[16:20])[0]
header_size=struct.unpack('<I',d[20:24])[0]
dtb_size=struct.unpack('<I',d[24:28])[0]
print('magic',hex(magic),'v',version,'page',page,'hdr',header_size,'ramdisk',vendor_ramdisk_size,'dtb',dtb_size)
ram=d[header_size:header_size+vendor_ramdisk_size]
print('ram head',ram[:4].hex())
open('/mnt/g/ios26/vendor_ramdisk.cpio.gz','wb').write(ram)
dtb=d[header_size+vendor_ramdisk_size:header_size+vendor_ramdisk_size+dtb_size]
open('/mnt/g/ios26/vendor.dtb','wb').write(dtb)
print('dtb',len(dtb),dtb[:4].hex())