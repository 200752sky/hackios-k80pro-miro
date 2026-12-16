import struct
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel/kernel.macho'
d=open(K,'rb').read()
needle=b'com.apple.iokit.IOStorageFamily\x00'
i=0; hits=[]
while True:
    j=d.find(needle,i)
    if j<0: break
    hits.append(j); i=j+1
print('hits', [hex(h) for h in hits][:10])
for h in hits[:6]:
    base=h-16
    if base<0: continue
    nxt,iv,ident=struct.unpack_from('<QII',d,base)
    nm=d[base+16:base+80].split(b'\x00')[0].decode(errors='replace')
    refc,pad=struct.unpack_from('<iI',d,base+144)
    addr,size,hdr,start,stop=struct.unpack_from('<QQQQQ',d,base+152)
    print(hex(base), 'id',hex(ident),'name',nm[:40],'refc',refc,'addr',hex(addr),'size',hex(size),'start',hex(start),'stop',hex(stop))