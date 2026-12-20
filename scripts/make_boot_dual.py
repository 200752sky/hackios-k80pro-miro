#!/usr/bin/env python3
"""Build a K80 standalone boot image whose kernel is gzip(BootShim + UEFI FD + XNUP payload).

usage: make_boot_dual.py --ref boot26-net1.img --fd SILICIUM_UEFI.fd --payload K80Pro-standalone.bin -o boot-ios-dual.img

The output must still be padded to 96 MiB and given an AVB hash footer before flashing boot_b.
"""
import argparse, gzip, hashlib, io, struct, zlib
ap=argparse.ArgumentParser(); ap.add_argument("--ref",required=True); ap.add_argument("--fd",required=True); ap.add_argument("--payload",required=True); ap.add_argument("-o","--output",required=True); a=ap.parse_args()
d=open(a.ref,"rb").read(); hdr=bytearray(d[:4096]); ksz=struct.unpack_from("<I",hdr,8)[0]
z=zlib.decompressobj(31); blob=z.decompress(d[4096:4096+ksz]); fdt=z.unused_data; after=d[4096+ksz:]
shim=blob[:176]; fd=open(a.fd,"rb").read(); pay=open(a.payload,"rb").read()
assert len(fd)==3145728 and pay[:4]==b"XNUP" and struct.unpack_from("<I",pay,4)[0]==len(pay)-8
buf=io.BytesIO()
with gzip.GzipFile(fileobj=buf,mode="wb",compresslevel=9,mtime=0) as g: g.write(shim+fd+pay)
k2=buf.getvalue()+fdt; struct.pack_into("<I",hdr,8,len(k2)); img=bytes(hdr)+k2+after; open(a.output,"wb").write(img)
print("wrote",a.output,len(img),hashlib.sha256(img).hexdigest())
