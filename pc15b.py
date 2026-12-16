import json, struct
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel'
rep=json.load(open(K+'/kernel.json'))
slide=int(rep['statistics']['segment_layout']['__TEXT_EXEC']['new'],16)-int(rep['statistics']['segment_layout']['__TEXT_EXEC']['old'],16)
N='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/mach.development.bcm2837.unstripped.noctf'
d=open(N,'rb').read()
magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII',d,0)
off=32; segs=[]
for i in range(nc):
    cmd,cmdsize=struct.unpack_from('<II',d,off)
    if cmd==0x19:
        va,vs,fo,fs=struct.unpack_from('<QQQQ',d,off+24); segs.append((va,vs,fo,fs))
    off+=cmdsize
nt=(0xfffffff00af0f870-slide)&0xFFFFFFFFFFFFFFFF
fo=None
for va,vs,o,fs in segs:
    if va<=nt<va+vs: fo=o+(nt-va); break
base=nt-0x40
open('/mnt/g/ios26/pc15b.bin','wb').write(d[fo-0x40:fo+0x50])
print('adjust',hex(base))