import struct
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel/kernel.macho'
d=open(K,'rb').read()
needle=b'com.apple.iokit.IOStorageFamily\x00'
i=0
while True:
    j=d.find(needle,i)
    if j<0: break
    base=j-16
    if base>=0 and j+len(needle)<=len(d):
        nm=d[base+16:base+80].split(b'\x00')[0]
        ver=d[base+80:base+144].split(b'\x00')[0]
        if nm==b'com.apple.iokit.IOStorageFamily' and ver[:1].isdigit():
            addr,size,hdr,start,stop=struct.unpack_from('<QQQQQ',d,base+160)
            print(hex(base),'ver',ver,'addr',hex(addr),'size',hex(size),'start',hex(start),'stop',hex(stop))
    i=j+1
print('total scan done')