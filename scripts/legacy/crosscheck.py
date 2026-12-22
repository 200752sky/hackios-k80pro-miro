import struct
d=open('/mnt/g/ios26/chainwalk2.py').read()
# reuse parse approach quickly
exec(open('/mnt/g/ios26/chainwalk2.py').read().split('dataoff=fix[0]')[0])
dataoff=fix[0]
ver,starts_off,*_=struct.unpack_from('<7I',d,dataoff)
base=dataoff+starts_off
seg_count,=struct.unpack_from('<I',d,base)
offs=struct.unpack_from('<%dI'%seg_count,d,base+4)
issues=[]
for si,so in enumerate(offs):
    if so==0: continue
    p=base+so
    size,page_size,pfmt,segoff,max_valid,page_count=struct.unpack_from('<IHHQIH',d,p)
    starts=struct.unpack_from('<%dH'%page_count,d,p+22)
    for pg,st in enumerate(starts):
        if st==0xFFFF or (st & 0x8000): continue
        off=st; sites=0
        while True:
            if off>=page_size: issues.append((si,pg,'cross',hex(off),sites)); break
            va=kc+segoff+pg*page_size+off
            fo=va2fo(va)
            raw,=struct.unpack_from('<Q',d,fo)
            nxt=(raw>>51)&0xFFF
            if nxt==0: break
            off+=nxt*4; sites+=1
            if sites>3000: issues.append((si,pg,'runaway',sites)); break
print('crossing/runaway issues:',len(issues))
for x in issues[:10]: print(x)