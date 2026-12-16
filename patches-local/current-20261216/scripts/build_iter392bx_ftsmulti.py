import struct,hashlib
src=r'G:\ios26\work\wifi-work\iter392bw-cool2.bin'; out=r'G:\ios26\work\wifi-work\iter392bx-ftsmulti.bin'
k=open(r'G:\ios26\work\bt-src\kernel-ftsmulti.macho','rb').read()
d=open(src,'rb').read(); b=d[8:]; entries=[]; off=0
while off+24<=len(b):
    nm=b[off:off+16].split(b'\0')[0].decode('latin1')
    if not nm: break
    sz=struct.unpack_from('<I',b,off+16)[0]; dat=bytearray(b[off+24:off+24+sz]); entries.append([nm,dat]); off+=24+((sz+15)//16)*16
for e in entries:
    if e[0]=='kernel': e[1]=bytearray(k); print('kernel set',len(k))
    if e[0]=='cmdline':
        c=bytes(e[1]).rstrip(b'\0'); assert b'fts_debug=1' not in c; c+=b' fts_debug=1'; e[1]=bytearray(c+b'\0'); print('cmdline',len(c)+1)
nb=b''
for nm,dat in entries:
    nb+=nm.encode().ljust(16,b'\0')+struct.pack('<II',len(dat),0)+bytes(dat)
    if len(dat)%16: nb+=b'\0'*(16-len(dat)%16)
nb+=b'\0'*24; p=struct.pack('<II',0x50554E58,len(nb))+nb; open(out,'wb').write(p); print('wrote',out,len(p),hashlib.sha256(p).hexdigest())