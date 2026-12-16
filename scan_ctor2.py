import struct, json, bisect
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel'
d=open(K+'/kernel.macho','rb').read()
magic,_,_,ft,nc,_,_=struct.unpack_from('<IIIIIII',d,0)
off=32; segs=[]
for i in range(nc):
    cmd,cmdsize=struct.unpack_from('<II',d,off)
    if cmd==0x19:
        name=d[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
        va,vs,fo,fs=struct.unpack_from('<QQQQ',d,off+24); segs.append((name,va,vs,fo,fs))
    off+=cmdsize
def vatoff(va):
    for n,v,vs,o,fs in segs:
        if v<=va<v+vs: return o+(va-v)
    return None
pc=0xfffffff009f85110
fo=vatoff(pc)
codes=d[fo:fo+2048]
m=json.load(open(K+'/kernel.map.json'))
natives={}
for k,v in m['functions'].items():
    natives[int(v['native'],16)]=v.get('name') or '?'
nat=sorted(natives)
slide=0x3480000
def native_name(addr):
    a=addr-slide
    i=bisect.bisect_right(nat,a)-1
    if i>=0 and a-nat[i]<0x2000: return natives[nat[i]]+'+'+hex(a-nat[i])
    return None
for i in range(0,len(codes)-4,4):
    w=struct.unpack_from('<I',codes,i)[0]
    if (w>>26)&0x3f == 0x25:
        imm=w&0x3FFFFFF
        if imm&(1<<25): imm-=1<<26
        tgt=(pc+i+(imm<<2))&0xFFFFFFFFFFFFFFFF
        nm=native_name(tgt)
        if nm: print('BL',hex(pc+i),'->',hex(tgt),nm)