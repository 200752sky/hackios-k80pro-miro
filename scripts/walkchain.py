import struct
d=open('/mnt/g/ios26/boot26_kernel.macho','rb').read()
def decode(v):
    target=v & 0x3FFFFFFF
    cache=(v>>30)&3
    div=(v>>32)&0xFFFF
    addrdiv=(v>>48)&1
    key=(v>>49)&3
    nxt=(v>>51)&0xFFF
    auth=(v>>63)&1
    return target,cache,div,addrdiv,key,nxt,auth
seg_off=0x545c000
page_size=0x4000
page=46
def walk(chain_off,start_in_page,limit=200):
    off=start_in_page; res=[]
    for i in range(limit):
        faddr=seg_off+page*page_size+off
        v=struct.unpack_from('<Q',d,faddr)[0]
        t,c,div,ad,key,nxt,auth=decode(v)
        res.append((off,hex(v),t,c,div,ad,key,nxt,auth))
        if nxt==0: break
        off=off+nxt*4
    return res
res=walk(0,0x48)
print('entries',len(res))
for r in res:
    print(hex(r[0]),r[1],'target',hex(r[2]),'cache',r[3],'div',r[4],'addrdiv',r[5],'key',r[6],'next',r[7],'auth',r[8])
print('static_ifinit off in page', hex(0x5517a90-(seg_off+page*page_size)))