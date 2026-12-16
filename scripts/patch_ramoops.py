#!/usr/bin/env python3
"""Add pagani-ramoops=1 to unixnu.toml args (ESP patched correctly) and repack boot26-fixed-ramoops.img."""
import struct, gzip
G='/mnt/g/ios26'
esp=bytearray(open(G+'/boot26_esp_fb2.img','rb').read())
bps,spc,rsvd,nfats=struct.unpack_from('<HBHB',esp,11)
fatsz=struct.unpack_from('<I',esp,36)[0]; rootclus=struct.unpack_from('<I',esp,44)[0]
fat_off=rsvd*bps; fat=esp[fat_off:fat_off+fatsz*bps]; data_off=fat_off+nfats*fatsz*bps; CL=spc*bps
def co(c): return data_off+(c-2)*CL
def fn(c): return struct.unpack_from('<I',fat,c*4)[0]&0x0FFFFFFF
def chain(c):
    o=[]
    while 2<=c<0x0FFFFFF8: o.append(c); c=fn(c)
    return o
def rd(c): return b''.join(esp[co(x):co(x)+CL] for x in chain(c))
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
        out.append({'name':nm,'clus':struct.unpack_from('<H',e,26)[0]|(struct.unpack_from('<H',e,20)[0]<<16),'size':struct.unpack_from('<I',e,28)[0],'dirclus':clus,'dirent':i-32})
    return out
def write(c,data):
    cs=chain(c); alloc=len(cs)*CL; assert len(data)<=alloc,(len(data),alloc)
    buf=data+b'\x00'*(alloc-len(data))
    for i,cl in enumerate(cs): esp[co(cl):co(cl)+CL]=buf[i*CL:(i+1)*CL]
def setsize(entry,size):
    cs=chain(entry['dirclus']); rel=entry['dirent']%CL; ci=entry['dirent']//CL
    struct.pack_into('<I',esp,co(cs[ci])+rel+28,size)
root=parse(rootclus); efi=[x for x in root if x['name'].lower()=='efi'][0]
unx=[x for x in parse(efi['clus']) if x['name'].lower()=='unixnu'][0]
t=[x for x in parse(unx['clus']) if x['name'].lower()=='unixnu.toml'][0]
text=rd(t['clus'])[:t['size']].decode('utf-8').rstrip(chr(0))
if 'pagani-ramoops' not in text:
    text=text.replace(' pagani-panel=1',' pagani-ramoops=1 pagani-panel=1')
new=text.encode()
write(t['clus'],new); setsize(t,len(new))
print('toml size',t['size'],'->',len(new))
print('has ramoops:', 'pagani-ramoops=1' in text)
open(G+'/boot26_esp_ramoops.img','wb').write(bytes(esp))
shim=open(G+'/stub/boot26_blob.bin','rb').read()[:0xb0]
fd=open(G+'/boot26_fixed_fd.bin','rb').read()
blob=shim+fd+bytes(esp); gz=gzip.compress(blob,9)
orig=open(G+'/boot26.img','rb').read(); dtb=orig[28155612:28155612+3104]
kernel=gz+dtb; hb=bytearray(orig[:4096]); struct.pack_into('<I',hb,8,len(kernel))
out=bytes(hb)+kernel; out+=b'\x00'*((-len(out))%4096)
open(G+'/boot26-fixed-ramoops.img','wb').write(out)
print('boot26-fixed-ramoops.img',len(out))