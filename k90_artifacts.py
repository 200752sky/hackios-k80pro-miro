import struct, os
G='/mnt/g/ios26'
def head(p,n=64):
    d=open(p,'rb').read(n); return d
paths={
 'kernel-k90-miro.bin':G+'/kernel-k90-miro.bin',
 'payload.xnup':G+'/k90boot/payload.xnup',
 'handoff-loader-miro7.img':G+'/k90boot/handoff-loader-miro7.img',
 'flashboot.apfs':G+'/k90boot/flashboot.apfs',
}
for k,p in paths.items():
    if not os.path.exists(p): print(k,'MISSING'); continue
    d=head(p)
    print(f'{k:28s} {os.path.getsize(p):>10} {d.hex()}')
print()
# android boot image header v4 check
p=paths['handoff-loader-miro7.img']
d=open(p,'rb').read(4096)
print('android magic', d[:8], d[:8]==b'ANDROID!')
if d[:8]==b'ANDROID!':
    kv=struct.unpack_from('<I',d,8)[0]
    print('kernel_size',struct.unpack_from('<I',d,8)[0],'kernel_addr',hex(struct.unpack_from('<I',d,12)[0]))
    print('hdr_version',struct.unpack_from('<I',d,40)[0], 'cmdline', d[44:44+512].split(b'\x00')[0])
