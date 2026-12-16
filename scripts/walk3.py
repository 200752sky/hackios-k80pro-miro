import struct
d=open('/mnt/g/ios26/boot26_kernel.macho','rb').read()
fx=(84099072,1518); fo,fs=fx
starts_offset=struct.unpack_from('<I',d,fo+4)[0]
base=fo+starts_offset
seg_count=struct.unpack_from('<I',d,base)[0]
segs=list(struct.unpack_from('<%dI'%seg_count,d,base+4))
si=base+segs[9]
size,page_size,pfmt,segoff,max_valid,page_count=struct.unpack_from('<IHHQIH',d,si)
starts=list(struct.unpack_from('<%dH'%page_count,d,si+22))
pg=46; st=starts[pg]
print('page',pg,'start',hex(st),'page_size',hex(page_size))
off=0 if st==0x8000 else st
auths=[]; entries=0
while True:
    v=struct.unpack_from('<Q',d,segoff+pg*page_size+off)[0]
    entries+=1
    if (v>>63)&1: auths.append((off,v))
    nxt=(v>>51)&0xFFF
    if nxt==0: break
    off+=nxt*4
    if off>=page_size: break
print('entries',entries,'auth',len(auths))
for o,v in auths[:8]:
    print('auth off',hex(o),'raw',hex(v),'target',hex(v&0x3FFFFFFF),'cache',(v>>30)&3,'div',(v>>32)&0xFFFF,'addrdiv',(v>>48)&1,'key',(v>>49)&3)