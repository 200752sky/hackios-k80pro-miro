import struct, zlib
G='/mnt/g/ios26'
for name in ('boot26-fixpac19.img',):
    d=open(G+'/'+name,'rb').read()
    ks=struct.unpack('<I',d[8:12])[0]; rs=struct.unpack('<I',d[12:16])[0]
    blob=d[4096:4096+ks]
    dec=zlib.decompressobj(16+zlib.MAX_WBITS)
    out=dec.decompress(blob)+dec.flush()
    print(name,'size',len(d),'kernel_size',ks,'ramdisk',rs,'inflated',len(out),'expected',176+0x300000+167772160)
    if out[176+0x300000:176+0x300000+4]==b'\x00' or True:
        esp=out[176+0x300000:]
        print('esp bytes',len(esp),'first4',esp[:4])