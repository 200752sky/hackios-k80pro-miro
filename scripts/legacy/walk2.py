import struct
d=open('/mnt/g/ios26/boot26_kernel.macho','rb').read()
seg_off=0x545c000; page_size=0x4000; page=46
def decode(v):
    return dict(target=v&0x3FFFFFFF,cache=(v>>30)&3,div=(v>>32)&0xFFFF,addrdiv=(v>>48)&1,key=(v>>49)&3,nxt=(v>>51)&0xFFF,auth=(v>>63)&1)
found=[]
maxentries=100000
for pg in range(46,48):
    for start in [struct.unpack_from('<H',d,0)[0]]:
        pass
# get page starts from fixups
fx=(84099072,1518)
fo,fs=fx
starts_offset=struct.unpack_from('<I',d,fo+4)[0]
base=fo+starts_offset
seg_count=struct.unpack_from('<I',d,base)[0]
segs=list(struct.unpack_from('<%dI'%seg_count,d,base+4))
si=base+segs[9]
size,page_size,pfmt,segoff,max_valid,page_count=struct.unpack_from('<IHHQIH',d,si)
starts=list(struct.unpack_from('<%dH'%page_count,d,si+22))
print('page_count',page_count,'page46 start',hex(starts[46]),'page47 start',hex(starts[47]) if page_count>47 else None)
for pg in (46,47):
    st=starts[pg]
    if st==0xFFFF: continue
    off=0 if st==0x8000 else st
    # 0x8000 means chain starts at page start? kernel cache: 0x8000 flag? for 4-byte? handle: if st==0x8000 off=0
    if st==0x8000: off=0
    while True:
        fa=segoff+pg*page_size+off
        v=struct.unpack_from('<Q',d,fa)[0]
        e=decode(v)
        if e['auth']:
            found.append((pg,off,v,e))
        if e['nxt']==0: break
        off+=e['nxt']*4
        if off>=page_size: break
print('auth entries in pages 46-47:',len(found))
for pg,off,v,e in found[:10]:
    print('page',pg,'off',hex(off),hex(v),hex(e['target']),'cache',e['cache'],'div',e['div'],'addrdiv',e['addrdiv'],'key',e['key'],'auth',e['auth'])
# also check exact slots 0x3a90 and 0x3a98
for pg in (46,47):
    for target_off in (0x3a90,0x3a98):
        fa=segoff+pg*page_size+target_off
        if fa+8<=len(d):
            v=struct.unpack_from('<Q',d,fa)[0]
            print('page',pg,'off',hex(target_off),'raw',hex(v),decode(v))