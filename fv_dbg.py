import struct, lzma, uuid, zlib
import importlib.util
spec=importlib.util.spec_from_file_location('fd','/mnt/g/ios26/fv_diff.py')
src=open('/mnt/g/ios26/fv_diff.py').read()
# reuse functions by exec up to extract only
ns={}
exec(src.split("G='/mnt/g/ios26'")[0], ns)
fv_files=ns['fv_files']; load=ns['load_fd_from_img']
good=load('/mnt/g/ios26/boot26-auto24.img')
files,flen=fv_files(good,0)
for g,t,sz,off in files:
    print(g,'type',hex(t),'size',hex(sz),'off',hex(off))
    f=good[off:off+sz]
    s=24
    while s+4<=len(f):
        ssz=f[s]|(f[s+1]<<8)|(f[s+2]<<16); st=f[s+3]
        if ssz<4: break
        extra=''
        if st==0x02:
            ga=f[s+4:s+20]; extra=' guid='+str(uuid.UUID(bytes_le=ga)).upper()
        print('   sec type',hex(st),'size',hex(ssz),extra)
        s+=(ssz+3)//4*4
