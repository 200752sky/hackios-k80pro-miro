import struct, zlib, hashlib, os
G='/mnt/g/ios26'
def payload(p):
    d=open(p,'rb').read(); ks=struct.unpack('<I',d[8:12])[0]
    dec=zlib.decompressobj(16+zlib.MAX_WBITS); out=dec.decompress(d[0x1000:0x1000+ks])+dec.flush()
    return out
for n in ['boot26.img','boot26-fixed.img','boot26-auto24.img','boot26-auto1.img']:
    o=payload(G+'/'+n)
    esp=o[176+0x300000:]
    print(f'{n:24s} total {len(o):>10} esp {len(esp):>10} shasum {hashlib.sha256(esp).hexdigest()[:16]} first16 {esp[:16].hex()}')
    os.makedirs(G+'/work',exist_ok=True)
    open(G+'/work/esp_'+n.replace('.img','')+'.img','wb').write(esp)
