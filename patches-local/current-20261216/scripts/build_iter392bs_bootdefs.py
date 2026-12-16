import struct, hashlib, os
W=r'G:\ios26\work\wifi-work'
def parse(path):
    d=open(path,'rb').read(); off=8; ents={}
    while off+24<=len(d):
        n=d[off:off+16].split(b'\x00')[0].decode('latin1')
        if not n: break
        sz,rsv=struct.unpack_from('<II',d,off+16); ents[n]=d[off+24:off+24+sz]; off+=24+((sz+15)//16)*16
    return ents
def build(out,e):
    body=b''
    for name in ('kernel','ramdisk','cmdline','memsize','identity'):
        data=e[name]
        body+=name.encode().ljust(16,b'\x00')+struct.pack('<II',len(data),0)+data
        if len(data)%16: body+=b'\x00'*(16-len(data)%16)
    body+=b'\x00'*24
    p=struct.pack('<II',0x50554E58,len(body))+body
    open(out,'wb').write(p); return p
e=parse(os.path.join(W,'iter392ba-bt4-chip.bin'))
e['kernel']=open(r'G:\ios26\work\bt-src\kernel-bootdefs.macho','rb').read()
print('kernel',len(e['kernel']),hashlib.sha256(e['kernel']).hexdigest()[:16])
e['ramdisk']=open(os.path.join(W,'root-p4-bt11.apfs'),'rb').read()
print('ramdisk',len(e['ramdisk']),hashlib.sha256(e['ramdisk']).hexdigest()[:16])
p=build(os.path.join(W,'iter392bs-bootdefs.bin'),e); print('payload',len(p),hashlib.sha256(p).hexdigest())