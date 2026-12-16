import struct
N='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/mach.development.bcm2837.unstripped.noctf'
d=open(N,'rb').read()
magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII',d,0)
off=32; segs=[]
for i in range(nc):
    cmd,cmdsize=struct.unpack_from('<II',d,off)
    if cmd==0x19:
        va,vs,fo,fs=struct.unpack_from('<QQQQ',d,off+24)
        segs.append((va,vs,fo,fs))
    off+=cmdsize
va=0xfffffff007bc05bc
fo=None
for sva,vs,o,fs in segs:
    if sva<=va<sva+vs: fo=o+(va-sva); break
print('fo',hex(fo))
open('/mnt/g/ios26/pearg.bin','wb').write(d[fo-0x40:fo+0x100])
print('adjust',hex(va-0x40))