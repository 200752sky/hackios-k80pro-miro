import struct, lzma, hashlib, uuid, zlib

def fv_files(d, base=0):
    assert d[base+0x28:base+0x2c]==b'_FVH', d[base+0x28:base+0x2c]
    fv_len=struct.unpack_from('<Q',d,base+0x20)[0]
    hdr_len=struct.unpack_from('<H',d,base+0x30)[0]
    off=base+hdr_len
    out=[]
    while off+24 <= base+fv_len:
        g=d[off:off+16]
        if g==b'\xff'*16: break
        t=d[off+18]
        sz=d[off+20]|(d[off+21]<<8)|(d[off+22]<<16)
        if sz==0: break
        out.append((str(uuid.UUID(bytes_le=g)).upper(), t, sz, off))
        off += (sz+7)//8*8
    return out, fv_len

def extract_fvmain(fd):
    files, flen = fv_files(fd, 0)
    print('outer fv files', len(files), 'len', hex(flen))
    for g,t,sz,off in files:
        if t!=0x07: continue
        f=fd[off:off+sz]; s=24
        while s+4 <= len(f):
            ssz=f[s]|(f[s+1]<<8)|(f[s+2]<<16); st=f[s+3]
            if ssz<4: break
            if st==0x02:
                ga=f[s+4:s+20]; doff=struct.unpack_from('<H',f,s+20)[0]
                payload=f[s+doff:s+ssz]
                gs=str(uuid.UUID(bytes_le=ga)).upper()
                print('  guided', gs, 'payload', len(payload))
                if gs.startswith('EE4E5898'):
                    return lzma.LZMADecompressor(format=lzma.FORMAT_ALONE).decompress(payload)
            s += (ssz+3)//4*4
    return None

def load_fd_from_img(p):
    d=open(p,'rb').read(); page=4096; ks=struct.unpack('<I',d[8:12])[0]
    dec=zlib.decompressobj(16+zlib.MAX_WBITS); out=dec.decompress(d[page:page+ks])+dec.flush()
    return out[176:176+0x300000]

G='/mnt/g/ios26'
good = load_fd_from_img(G+'/boot26-auto24.img')
cur  = open('/home/g12233/mu-silicium-miro/Build/miroPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd','rb').read()
gv = extract_fvmain(good); cv = extract_fvmain(cur)
print('good fvmain', None if gv is None else hex(len(gv)), 'cur', None if cv is None else hex(len(cv)))
if gv and cv:
    open('/tmp/good_fvmain.bin','wb').write(gv); open('/tmp/cur_fvmain.bin','wb').write(cv)
    gf,_=fv_files(gv,0); cf,_=fv_files(cv,0)
    print('good mods', len(gf), 'cur mods', len(cf))
    gset={x[0] for x in gf}; cset={x[0] for x in cf}
    print('only-good', sorted(gset-cset))
    print('only-cur ', sorted(cset-gset))
    gm={x[0]:x[2] for x in gf}; cm={x[0]:x[2] for x in cf}
    n=0
    for k in sorted(gset&cset):
        if gm[k]!=cm[k]: print('size', k, gm[k], '->', cm[k]); n+=1
    print('size-changed', n)
