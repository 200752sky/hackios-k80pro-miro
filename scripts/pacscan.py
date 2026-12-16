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
arm_init=0xfffffff007c7007c
fo=None
for va,vs,o,fs in segs:
    if va<=arm_init<va+vs: fo=o+(arm_init-va); break
print('arm_init fo',hex(fo))
open('/mnt/g/ios26/arminit_native.bin','wb').write(d[fo:fo+0x600])
# scan for ptrauth instructions in whole native text
pac_ops={0xDAC10000:'pacia',0xDAC10400:'pacib',0xDAC10800:'pacda',0xDAC10C00:'pacdb',0xDAC11000:'autia',0xDAC11400:'autib',0xDAC11800:'autda',0xDAC11C00:'autdb'}
count=0; hits=[]
for va,vs,o,fs in segs:
    if not fs: continue
    for i in range(o,o+fs-4,4):
        w,=struct.unpack_from('<I',d,i)
        base=w & 0xFFFFFC00
        if base in pac_ops:
            count+=1
            if len(hits)<5: hits.append((va+(i-o),pac_ops[base]))
print('ptrauth instr count',count,'sample',[(hex(a),n) for a,n in hits])
echo=0