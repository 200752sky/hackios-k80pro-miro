import struct,hashlib
src=r'G:\ios26\work\wifi-work\iter392bu-ufsh8b.bin'
out=r'G:\ios26\work\wifi-work\iter392bv-cool.bin'
d=open(src,'rb').read(); body=d[8:]; entries=[]; off=0
while off+24<=len(body):
    nm=body[off:off+16].split(b'\0')[0].decode('latin1')
    if not nm: break
    sz=struct.unpack_from('<I',body,off+16)[0]; dat=body[off+24:off+24+sz]; entries.append([nm,bytearray(dat)]); off+=24+((sz+15)//16)*16
for e in entries:
    if e[0]=='cmdline':
        c=bytes(e[1]).rstrip(b'\0')
        s=c.replace(b'touch_poll_us=1000',b'touch_poll_us=4000').replace(b'fb_threads=4',b'fb_threads=2')
        assert b'touch_poll_us=4000' in s and b'fb_threads=2' in s
        s=s+b' cpufreq_mhz=2400 psci_idle=1 psci_cl5=1'
        e[1]=bytearray(s+b'\0')
        print('cmdline len',len(s)+1)
assert any(e[0]=='cmdline' for e in entries)
nb=b''
for nm,dat in entries:
    nb+=nm.encode().ljust(16,b'\0')+struct.pack('<II',len(dat),0)+bytes(dat)
    if len(dat)%16: nb+=b'\0'*(16-len(dat)%16)
nb+=b'\0'*24
p=struct.pack('<II',0x50554E58,len(nb))+nb
open(out,'wb').write(p)
print('wrote',out,len(p),hashlib.sha256(p).hexdigest())