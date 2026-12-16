import struct, zlib, hashlib, sys
G='/mnt/g/ios26'
def fd_of(p):
    d=open(p,'rb').read()
    page=4096; ks=struct.unpack('<I',d[8:12])[0]
    blob=d[page:page+ks]
    dec=zlib.decompressobj(16+zlib.MAX_WBITS); out=dec.decompress(blob)+dec.flush()
    return out[:176], out[176:176+0x300000], out[176+0x300000:]
for name in ['boot26.img','boot26-fixed.img','boot26-auto24.img','boot26-auto21.img','boot26-auto1.img']:
    try:
        shim, fd, esp = fd_of(G+'/'+name)
        print(name, 'fdsha', hashlib.sha256(fd).hexdigest()[:16], 'fdlen', len(fd), 'esp', len(esp), 'shimsha', hashlib.sha256(shim).hexdigest()[:12])
    except Exception as e:
        print(name, 'ERR', e)