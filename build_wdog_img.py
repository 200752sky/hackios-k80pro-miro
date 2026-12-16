import struct, zlib, os, subprocess, gzip, io
SRC='/mnt/g/ios26/boot26-fixed.img'
FD='/mnt/g/ios26/boot26_fixed_fd.bin'
NEWK='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel/kernel.macho'
ESP_SRC='/mnt/g/ios26/boot26_esp'
ESP_IMG='/mnt/g/ios26/esp_wdog.img'
OUT='/mnt/g/ios26/boot26-wdog.img'

d=open(SRC,'rb').read(); page=4096
kernel_size=struct.unpack('<I',d[8:12])[0]
blob=d[page:page+kernel_size]
dec=zlib.decompressobj(16+zlib.MAX_WBITS); out=dec.decompress(blob)+dec.flush()
tail=blob[len(blob)-len(dec.unused_data):]
shim=out[:176]
assert len(out)==176+0x300000+167772160
print('shim',len(shim),'dtb',len(tail))

# toml: append new args if missing
toml=open(ESP_SRC+'/EFI/UniXNU/unixnu.toml').read()
print("args left untouched")

# build ESP
if os.path.exists(ESP_IMG): os.unlink(ESP_IMG)
subprocess.run(['truncate','-s','167772160',ESP_IMG],check=True)
subprocess.run(['mkfs.vfat','-F','32','-n','MIROESP',ESP_IMG],check=True,stdout=subprocess.DEVNULL)
subprocess.run(['mmd','-i',ESP_IMG,'::/EFI'],check=True)
subprocess.run(['mcopy','-i',ESP_IMG,'-s',ESP_SRC+'/EFI/UniXNU','::/EFI/'],check=True)
subprocess.run(['mcopy','-i',ESP_IMG,'-o',NEWK,'::/EFI/UniXNU/Payloads/kernel.macho'],check=True)
esp=open(ESP_IMG,'rb').read()
print('esp size',len(esp))

payload=shim+open(FD,'rb').read()+esp
print('payload',len(payload))
buf=io.BytesIO()
with gzip.GzipFile(fileobj=buf,mode='wb',compresslevel=9,mtime=0) as g: g.write(payload)
gz=buf.getvalue()
print('gzip',len(gz))
kern=gz+tail
hdr=bytearray(d[:page])
struct.pack_into('<I',hdr,8,len(kern))
struct.pack_into('<I',hdr,12,0)
img=bytes(hdr)+kern
pad=(-len(img))%page
img+=b'\x00'*pad
open(OUT,'wb').write(img)
print('wrote',OUT,len(img))