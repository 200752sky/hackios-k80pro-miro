#!/usr/bin/env python3
"""Patch unixnu.toml in ESP (fb args) with correct FAT directory size, repack boot26-fixed-fb2.img."""
import struct, gzip
G='/mnt/g/ios26'
esp=bytearray(open(G+'/boot26_esp.img','rb').read())
bps,spc,rsvd,nfats=struct.unpack_from('<HBHB',esp,11)
fatsz=struct.unpack_from('<I',esp,36)[0]
rootclus=struct.unpack_from('<I',esp,44)[0]
fat_off=rsvd*bps; fat=esp[fat_off:fat_off+fatsz*bps]
data_off=fat_off+nfats*fatsz*bps; CL=spc*bps
def clus_off(c): return data_off+(c-2)*CL
def fat_next(c): return struct.unpack_from('<I',fat,c*4)[0]&0x0FFFFFFF
def chain(c):
    out=[]
    while 2<=c<0x0FFFFFF8: out.append(c); c=fat_next(c)
    return out
def read_clus(c): return bytes(esp[clus_off(c):clus_off(c)+CL])
def read_dir(c): return b''.join(read_clus(x) for x in chain(c))
def parse_dir(clus):
    d=read_dir(clus); out=[]; lfn=[]
    i=0
    while i+32<=len(d):
        e=d[i:i+32]; i+=32
        if e[0]==0: break
        if e[0]==0xE5: lfn=[]; continue
        attr=e[11]
        if attr==0x0F: lfn.insert(0,e[1:11]+e[14:26]+e[28:32]); continue
        nm=None
        if lfn:
            nm=b''.join(lfn).decode('utf-16-le','replace').split(chr(0))[0]; lfn=[]
        short=e[:8].decode('latin1').rstrip(); ext=e[8:11].decode('latin1').rstrip()
        if not nm: nm=short+('.'+ext if ext else '')
        out.append({'name':nm,'attr':attr,'clus':struct.unpack_from('<H',e,26)[0]|(struct.unpack_from('<H',e,20)[0]<<16),'size':struct.unpack_from('<I',e,28)[0],'dirent':i-32,'dirclus':clus})
    return out
def write_file(c, data):
    cs=chain(c); alloc=len(cs)*CL
    assert len(data)<=alloc, (len(data),alloc)
    buf=data+b'\x00'*(alloc-len(data))
    for i,cl in enumerate(cs): esp[clus_off(cl):clus_off(cl)+CL]=buf[i*CL:(i+1)*CL]
def set_size(entry, size):
    # find the directory entry location in its cluster chain
    d=read_dir(entry['dirclus'])
    off=entry['dirent']
    # write back into esp: locate cluster+offset
    cs=chain(entry['dirclus']); pos=off
    # dir entries fit in first cluster typically
    rel=off%CL; ci=off//CL
    struct.pack_into('<I', esp, clus_off(cs[ci])+rel+28, size)
root=parse_dir(rootclus)
efi=[e for e in root if e['name'].lower()=='efi'][0]
unixnu=[e for e in parse_dir(efi['clus']) if e['name'].lower()=='unixnu'][0]
ents=parse_dir(unixnu['clus'])
toml=[e for e in ents if e['name'].lower()=='unixnu.toml'][0]
content=b''.join(read_clus(c) for c in chain(toml['clus']))[:toml['size']]
text=content.decode('utf-8').rstrip(chr(0))
fb=' fbwidth=1440 fbheight=3200 fbpitch=5760 fb_hz=120 fb_ca_hz=120'
if 'fbwidth=' not in text: text=text.replace(' pagani-panel=1',' pagani-panel=1'+fb)
new=text.encode('utf-8')
write_file(toml['clus'], new)
set_size(toml, len(new))
print('toml old size',toml['size'],'new size',len(new),'alloc',len(chain(toml['clus']))*CL)
print(text[:400])
open(G+'/boot26_esp_fb2.img','wb').write(bytes(esp))
shim=open(G+'/stub/boot26_blob.bin','rb').read()[:0xb0]
fd=open(G+'/boot26_fixed_fd.bin','rb').read()
blob=shim+fd+bytes(esp); gz=gzip.compress(blob,9)
orig=open(G+'/boot26.img','rb').read()
dtb=orig[28155612:28155612+3104]
kernel=gz+dtb
hb=bytearray(orig[:4096]); struct.pack_into('<I',hb,8,len(kernel))
out=bytes(hb)+kernel; out+=b'\x00'*((-len(out))%4096)
open(G+'/boot26-fixed-fb2.img','wb').write(out)
print('boot26-fixed-fb2.img',len(out))