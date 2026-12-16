import struct
N='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/mach.development.bcm2837.unstripped.noctf'
d=open(N,'rb').read()
magic,_,_,ft,nc,_,_=struct.unpack_from('<IIIIIII',d,0)
off=32; segs=[]
for i in range(nc):
    cmd,cmdsize=struct.unpack_from('<II',d,off)
    if cmd==0x19:
        va,vs,fo,fs=struct.unpack_from('<QQQQ',d,off+24); segs.append((va,vs,fo,fs))
    off+=cmdsize
pc=0xfffffff007a2e120
def vatoff(va):
    for v,vs,fo,fs in segs:
        if v<=va<v+vs: return fo+(va-v)
fo=vatoff(pc-64)
open('/mnt/g/ios26/pm2.bin','wb').write(d[fo:fo+160])
print('ok',hex(fo))