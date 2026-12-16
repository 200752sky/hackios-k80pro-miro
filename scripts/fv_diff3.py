import struct, lzma, uuid, zlib

def fv_files(d, base=8):
    assert d[base+0x28:base+0x2c]==b'_FVH', d[base+0x28:base+0x2c]
    fv_len=struct.unpack_from('<Q',d,base+0x20)[0]
    hdr_len=struct.unpack_from('<H',d,base+0x30)[0]
    off=base+hdr_len; out=[]
    while off+24 <= base+fv_len:
        g=d[off:off+16]
        if g==b'\xff'*16: break
        t=d[off+18]
        sz=d[off+20]|(d[off+21]<<8)|(d[off+22]<<16)
        if sz==0: break
        out.append((str(uuid.UUID(bytes_le=g)).upper(), t, sz, off))
        off += (sz+7)//8*8
    return out, fv_len

gv=open('/tmp/good_fvmain.bin','rb').read(); cv=open('/tmp/cur_fvmain.bin','rb').read()
gf,gl=fv_files(gv); cf,cl=fv_files(cv)
print('good mods',len(gf),hex(gl),'cur mods',len(cf),hex(cl))
gset={x[0] for x in gf}; cset={x[0] for x in cf}
print('--- only in GOOD (auto24, boots) ---')
for x in sorted(gset-cset): print('  ',x)
print('--- only in CUR (13:48, blackscreen) ---')
for x in sorted(cset-gset): print('  ',x)
gm={x[0]:x[2] for x in gf}; cm={x[0]:x[2] for x in cf}
print('--- size changes ---')
for k in sorted(gset&cset):
    if gm[k]!=cm[k]: print('  ',k,hex(gm[k]),'->',hex(cm[k]))
# map guid->name from build Ffs dir + Guid.xref
import os
names={}
for line in open('/home/g12233/mu-silicium-miro/Build/miroPkg/RELEASE_CLANGPDB/FV/Guid.xref',errors='replace'):
    p=line.split()
    if len(p)>=2: names.setdefault(p[0].lower(),p[1])
print('--- names for differing entries ---')
for x in sorted(gset^cset): print('  ',x,names.get(x.lower(),'?'))
for k in sorted(gset&cset):
    if gm[k]!=cm[k]: print('  ',k,names.get(k.lower(),'?'),hex(gm[k]),'->',hex(cm[k]))
