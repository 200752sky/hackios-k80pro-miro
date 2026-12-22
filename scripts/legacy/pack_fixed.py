import struct, zlib, gzip, io
G='/mnt/g/ios26'
d=open(G+'/boot26.img','rb').read()
page=4096; ks=struct.unpack('<I',d[8:12])[0]
blob=d[page:page+ks]
dec=zlib.decompressobj(16+zlib.MAX_WBITS); out=dec.decompress(blob)+dec.flush()
tail=blob[len(blob)-len(dec.unused_data):]
shim=out[:176]
fd_new=open('/home/g12233/mu-silicium-miro/Build/miroPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd','rb').read()
assert len(fd_new)==0x300000, len(fd_new)
esp=out[176+0x300000:]
assert len(shim)==176
payload=shim+fd_new+esp
buf=io.BytesIO()
with gzip.GzipFile(fileobj=buf,mode='wb',compresslevel=9,mtime=0) as g: g.write(payload)
kern=buf.getvalue()+tail
hdr=bytearray(d[:page]); struct.pack_into('<I',hdr,8,len(kern)); struct.pack_into('<I',hdr,12,0)
img=bytes(hdr)+kern; img+=b'\x00'*((-len(img))%page)
open(G+'/boot26-fixed.img','wb').write(img)
print('wrote boot26-fixed.img', len(img), 'esp bytes', len(esp))