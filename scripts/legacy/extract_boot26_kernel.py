#!/usr/bin/env python3
import struct, hashlib, os
G='/mnt/g/ios26'
esp=open(G+'/boot26_esp.img','rb').read()
bps,spc,rsvd,nfats=struct.unpack_from('<HBHB',esp,11)
fatsz=struct.unpack_from('<I',esp,36)[0]; rootclus=struct.unpack_from('<I',esp,44)[0]
fat_off=rsvd*bps; fat=esp[fat_off:fat_off+fatsz*bps]; data_off=fat_off+nfats*fatsz*bps; CL=spc*bps
def co(c): return data_off+(c-2)*CL
def fn(c): return struct.unpack_from('<I',fat,c*4)[0]&0x0FFFFFFF
def chain(c):
    o=[]
    while 2<=c<0x0FFFFFF8: o.append(c); c=fn(c)
    return o
def rd(c,size=None):
    b=b''.join(esp[co(x):co(x)+CL] for x in chain(c))
    return b[:size] if size else b
def parse(clus):
    d=rd(clus); out=[]; lfn=[]; i=0
    while i+32<=len(d):
        e=d[i:i+32]; i+=32
        if e[0]==0: break
        if e[0]==0xE5: lfn=[]; continue
        a=e[11]
        if a==0x0F: lfn.insert(0,e[1:11]+e[14:26]+e[28:32]); continue
        nm=None
        if lfn: nm=b''.join(lfn).decode('utf-16-le','replace').split(chr(0))[0]; lfn=[]
        if not nm: nm=e[:8].decode('latin1').rstrip()+(('.'+e[8:11].decode('latin1').rstrip()) if e[8:11].strip() else '')
        out.append({'name':nm,'clus':struct.unpack_from('<H',e,26)[0]|(struct.unpack_from('<H',e,20)[0]<<16),'size':struct.unpack_from('<I',e,28)[0]})
    return out
root=parse(rootclus); efi=[x for x in root if x['name'].lower()=='efi'][0]
unx=[x for x in parse(efi['clus']) if x['name'].lower()=='unixnu'][0]
pl=[x for x in parse(unx['clus']) if x['name'].lower()=='payloads'][0]
k=[x for x in parse(pl['clus']) if x['name'].lower()=='kernel.macho'][0]
print('kernel entry size',k['size'])
data=rd(k['clus'],k['size'])
print('sha256',hashlib.sha256(data).hexdigest())
print('head',data[:8].hex(),'len',len(data))
open(G+'/boot26_kernel.macho','wb').write(data)
for pat in [b'pagani-ramoops',b'pagani-wdog',b'pagani-reset-after',b'sheng-log',b'offline-legacy-phase',b'boot_progress']:
    print(pat, data.count(pat))