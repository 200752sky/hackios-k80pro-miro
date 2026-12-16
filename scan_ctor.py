import struct, json
K='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel'
d=open(K+'/kernel.macho','rb').read()
magic,_,_,ft,nc,_,_=struct.unpack_from('<IIIIIII',d,0)
off=32; segs=[]; ents=[]
for i in range(nc):
    cmd,cmdsize=struct.unpack_from('<II',d,off)
    if cmd==0x19:
        name=d[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
        va,vs,fo,fs=struct.unpack_from('<QQQQ',d,off+24); segs.append((name,va,vs,fo,fs))
    elif cmd==0x80000035:
        eid_off=struct.unpack_from('<I',d,off+24)[0]
        eid=d[off+eid_off:].split(b'\x00')[0].decode(errors='replace')
        ents.append((eid,struct.unpack_from('<Q',d,off+16)[0]))
    off+=cmdsize
pc=0xfffffff009f85110
fo=None
for n,v,vs,o,fs in segs:
    if v<=pc<v+vs: fo=o+(pc-v); print('segment',n,'fileoff',hex(fo))
if fo is None:
    print('not in segments; maybe in fileset entry segments')
else:
    codes=d[fo:fo+512]
    print('bytes:',codes[:64].hex())
    targets=[]
    for i in range(0,512-4,4):
        w=struct.unpack_from('<I',codes,i)[0]
        if (w>>26)&0x3f == 0x25:  # BL
            imm=w&0x3FFFFFF
            if imm&(1<<25): imm-=1<<26
            tgt=(pc+i+ (imm<<2)) & 0xFFFFFFFFFFFFFFFF
            targets.append((pc+i,tgt))
    # resolve native names
    m=json.load(open(K+'/kernel.map.json'))
    natives={}
    for k,v in m['functions'].items():
        natives[int(v['native'],16)]=v.get('name') or '?'
    nat_addrs=sorted(natives)
    import bisect
    def owner(addr):
        for e,fo2 in ents:
            pass
    def native_name(addr):
        i=bisect.bisect_right(nat_addrs,addr)-1
        if i>=0 and addr-nat_addrs[i]<0x4000: return natives[nat_addrs[i]]+'+'+hex(addr-nat_addrs[i])
        return None
    for site,tgt in targets:
        print('BL at',hex(site),'->',hex(tgt), native_name(tgt) or '')