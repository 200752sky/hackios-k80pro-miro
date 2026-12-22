import struct
d=open('/mnt/g/ios26/boot26_kernel.macho','rb').read()
def parse(d, base):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', d, base)
    off=base+32; segs=[]; ents=[]
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II', d, off)
        if cmd==0x19:
            name=d[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
            va,vs,fo,fs=struct.unpack_from('<QQQQ', d, off+24)
            prot=struct.unpack_from('<I',d,off+60)[0]
            segs.append((name,va,vs,fo,fs,prot))
        elif cmd==0x80000035:
            vmaddr,fileoff=struct.unpack_from('<QQ', d, off+8)
            ents.append((vmaddr,fileoff))
        off+=cmdsize
    return segs,ents
segs,ents=parse(d,0)
allsegs=list(segs)
for vm,f in ents:
    s2,_=parse(d,f)
    allsegs+=s2
def dump(va,name):
    for nm,sva,vs,fo,fs,prot in allsegs:
        if sva<=va<sva+vs:
            o=fo+(va-sva)
            open('/mnt/g/ios26/'+name,'wb').write(d[o:o+0x100])
            print(name,'va',hex(va),'fo',hex(o))
            return
    print(name,'not mapped')
dump(0xfffffff00b08f840,'halt1.bin')
dump(0xfffffff00b08e2c4,'halt2.bin')