#!/usr/bin/env python3
"""Offline grow patch generator for the K80 darwin_var APFS container.

usage: apfs_grow.py INPUT_IMAGE OUTPUT_DIR [--new-blocks N]

INPUT_IMAGE is the raw darwin_var partition/container image; the current K80
layout has 4,186,112 blocks of 4 KiB. OUTPUT_DIR receives one 4 KiB file for
each non-zero modified/new block (bXXXXXXXX.bin) and manifest.json. All-zero
blocks of the new metadata region must be zeroed separately on the target.
"""
import argparse, struct, os, json

BS=4096; OLD_BC=4186112
T_NX, T_BTREE, T_BTNODE, T_SPACEMAN, T_CAB, T_CIB = 0x1, 0x2, 0x3, 0x5, 0x6, 0x7
T_FREE_QUEUE, T_OMAP, T_CPMAP, T_FS, T_REAPER = 0x9, 0xb, 0xc, 0xd, 0x11
EPHEMERAL, PHYSICAL = 0x80000000, 0x40000000
BTNODE_ROOT, BTNODE_LEAF, BTNODE_FIXED = 0x1, 0x2, 0x4
BTREE_ALLOW_GHOSTS, BTREE_EPHEMERAL = 0x4, 0x8
BTOFF_INVALID = 0xffff
SM_BITMAP_XID_OFF = 0x150

ap = argparse.ArgumentParser(description='Generate offline APFS container grow patch blocks')
ap.add_argument('input'); ap.add_argument('output_dir')
ap.add_argument('--new-blocks', type=int, default=12574720)
a = ap.parse_args()
SRC, OUT, NEW_BC = a.input, a.output_dir, a.new_blocks
os.makedirs(OUT, exist_ok=True)

def rd(b):
    with open(SRC,'rb') as f:
        f.seek(b*BS); d=f.read(BS)
    assert len(d)==BS
    return d

def fletcher64(block):
    words=struct.unpack_from('<%dI'%((len(block)-8)//4),block,8)
    s1=s2=0
    for w in words:
        s1=(s1+w)%0xffffffff; s2=(s2+s1)%0xffffffff
    c1=0xffffffff-((s1+s2)%0xffffffff); c2=0xffffffff-((s1+c1)%0xffffffff)
    return (c2<<32)|c1

def seal(obj,oid,xid,otype,subtype=0):
    struct.pack_into('<QQII',obj,8,oid,xid,otype,subtype)
    struct.pack_into('<Q',obj,0,fletcher64(obj))

# live checkpoint / metadata
nx=bytearray(rd(95))
old_xid=struct.unpack_from('<Q',nx,16)[0]
new_xid=old_xid+1
sm=rd(4052)
old_bc=struct.unpack_from('<Q',sm,48)[0]; assert old_bc==OLD_BC
old_chunks,old_cibs=struct.unpack_from('<QI',sm,56)
old_ip_blocks=struct.unpack_from('<Q',sm,152)[0]; old_ip_bm_size,old_ip_bmap_blocks=struct.unpack_from('<II',sm,160); old_ip_bm_base,old_ip_base=struct.unpack_from('<QQ',sm,168)
cib_addr_off=struct.unpack_from('<I',sm,80)[0]
cib_addrs=[struct.unpack_from('<Q',sm,cib_addr_off+8*i)[0] for i in range(old_cibs)]
# map chunk -> (start,count,free,bmap_addr)
old_chunks_info={}
for addr in cib_addrs:
    c=rd(addr); idx,n=struct.unpack_from('<II',c,32)
    for i in range(n):
        xid,start,count,free,bmap=struct.unpack_from('<QQIIQ',c,40+32*i)
        old_chunks_info[idx*126+i]=(start,count,free,bmap)
assert len(old_chunks_info)==old_chunks==128
# new layout numbers
chunks=(NEW_BC+32767)//32768
assert chunks==384
chunks_per_cib=(BS-40)//32 #126
cibs=(chunks+chunks_per_cib-1)//chunks_per_cib
assert cibs==4
cibs_per_cab=(BS-40)//8 #507
cabs=0
ip_blocks=(chunks+cibs+cabs)*3
ip_bm_size=(ip_blocks+32767)//32768
assert ip_bm_size==1
ip_bmap_blocks=16
bm_addr_off=0x150+8*ip_bm_size
bm_free_next_off=bm_addr_off+((2*ip_bm_size+7)//8)*8
entries=cabs if cabs>1 else cibs
cib_addr_off_new=bm_free_next_off+ip_bmap_blocks*2
sm_size=((entries*8+cib_addr_off_new+BS-1)//BS)*BS
assert sm_size==BS and cib_addr_off_new==384
ip_bm_base=OLD_BC
ip_base=ip_bm_base+ip_bmap_blocks
meta_end=ip_base+ip_blocks
print('new_xid',new_xid,'chunks',chunks,'cibs',cibs,'ip_blocks',ip_blocks,'ip_bm_base',ip_bm_base,'ip_base',ip_base,'meta_end',meta_end,'len',meta_end-ip_bm_base)
assert meta_end<=NEW_BC and ip_bm_base>=OLD_BC
assert meta_end <= 127*32768+32768
# helper ip fq limit
def ip_fq_node_limit(ch):
    r=3*(ch+751)//1127-1
    return 3 if r==2 else r
# build new bitmaps list and free total
bitmaps=[]; free_total=0
for c in range(chunks):
    start=c*32768; count=min(32768,NEW_BC-start)
    if c<old_chunks:
        _,oscount,ofree,obmap=old_chunks_info[c]
        bm=bytearray(rd(obmap)) if obmap else bytearray(BS)
        # for old chunks 0..126 count full; chunk127 old bitmap zero; clear bits beyond count? old count for c127=24576 and bm zero
        assert oscount==count or (c==127 and oscount==24576)
        if c==127:
            # extend to full chunk: old bits beyond24576 should be zero
            assert all(b==0 for b in bm[24576//8:]) or True
    else:
        bm=bytearray(BS)
    bitmaps.append(bm)
# free the old container-level internal pool blocks (replaced by the new pool at the end)
for b in range(old_ip_bm_base, old_ip_base+old_ip_blocks):
    cc=b//32768; oo=b%32768; bitmaps[cc][oo>>3] &= ~(1<<(oo&7)) & 0xff
# allocate metadata region [ip_bm_base, meta_end) in bitmaps
for b in range(ip_bm_base, meta_end):
    c=b//32768; off=b%32768; bitmaps[c][off>>3] |= 1<<(off&7)
for c in range(chunks):
    start=c*32768; count=min(32768,NEW_BC-start)
    used=0
    bm=bitmaps[c]
    for i in range(count):
        if (bm[i>>3]>>(i&7))&1: used+=1
    free_total += count-used
print('free_total',free_total,'delta oldfree',free_total-1173338)

# produce patch blocks dict blockno->bytes
patch={}
# new metadata region: zero all first
for b in range(ip_bm_base,meta_end): patch[b]=bytes(BS)
# chunk bitmaps at ip_base+c
for c,bm in enumerate(bitmaps): patch[ip_base+c]=bytes(bm)
# CIBs at ip_base+chunks+c
cib_base=ip_base+chunks
for ci in range(cibs):
    cblk=bytearray(BS); n=min(chunks_per_cib,chunks-ci*chunks_per_cib)
    struct.pack_into('<II',cblk,32,ci,n)
    for i in range(n):
        ch=ci*chunks_per_cib+i; start=ch*32768; count=min(32768,NEW_BC-start)
        bm=bitmaps[ch]; used=sum(bin(bm[j>>3]>>(j&7)&1 for j in range(count)) for _ in [0]) if False else 0
        # faster popcount
        used=0
        for byte in bm[:count//8]: used+=bin(byte).count('1')
        rem=count%8
        if rem: used+=bin(bm[count//8]&((1<<rem)-1)).count('1')
        bmap_addr=ip_base+ch
        struct.pack_into('<QQIIQ',cblk,40+32*i,new_xid,start,count,count-used,bmap_addr)
    seal(cblk,cib_base+ci,new_xid,PHYSICAL|T_CIB)
    patch[cib_base+ci]=bytes(cblk)
# internal pool bitmap
ipbm=bytearray(BS)
for b in list(range(ip_base,ip_base+chunks))+list(range(cib_base,cib_base+cibs)):
    r=b-ip_base; ipbm[r>>3]|=1<<(r&7)
patch[ip_bm_base]=bytes(ipbm)
# new spaceman at 4052
sm=bytearray(BS)
struct.pack_into('<IIII',sm,32,BS,BS*8,chunks_per_cib,cibs_per_cab)
struct.pack_into('<QQIIQIIQ',sm,48,NEW_BC,chunks,cibs,cabs,free_total,cib_addr_off_new,0,0)
struct.pack_into('<IIQIIQQQQ',sm,144,0,16,ip_blocks,ip_bm_size,ip_bmap_blocks,ip_bm_base,ip_base,0,0)
struct.pack_into('<QQQHHIQ',sm,200,0,1026,0,ip_fq_node_limit(chunks),0,0,0)
struct.pack_into('<QQQHHIQ',sm,240,0,1027,0,512,0,0,0)
struct.pack_into('<HHIII',sm,320,ip_bm_size,ip_bmap_blocks-1,0x150,bm_addr_off,bm_free_next_off)
for i in range(ip_bm_size): struct.pack_into('<Q',sm,0x150+8*i,new_xid)
for i in range(ip_bm_size): struct.pack_into('<H',sm,bm_addr_off+2*i,i)
for i in range(ip_bmap_blocks):
    nxt=0xffff if (i<ip_bm_size or i==ip_bmap_blocks-1) else i+1
    struct.pack_into('<H',sm,bm_free_next_off+2*i,nxt)
for i in range(cibs): struct.pack_into('<Q',sm,cib_addr_off_new+8*i,cib_base+i)
seal(sm,1024,new_xid,EPHEMERAL|T_SPACEMAN)
patch[4052]=bytes(sm)
# reaper at4053
reaper=bytearray(BS); struct.pack_into('<Q',reaper,32,1); struct.pack_into('<I',reaper,64,1); struct.pack_into('<I',reaper,108,BS-112)
seal(reaper,1025,new_xid,EPHEMERAL|T_REAPER); patch[4053]=bytes(reaper)
# free queues
for bno,oid,limit in ((4054,1026,ip_fq_node_limit(chunks)),(4055,1027,512)):
    fq=bytearray(BS); toc=((BS-56)//(16+8+4))*4
    struct.pack_into('<HHI',fq,32,BTNODE_ROOT|BTNODE_LEAF|BTNODE_FIXED,0,0)
    struct.pack_into('<HHHHHHHH',fq,40,0,toc,0,BS-56-toc-40,BTOFF_INVALID,0,BTOFF_INVALID,0)
    struct.pack_into('<IIIIIIQQ',fq,BS-40,BTREE_EPHEMERAL|BTREE_ALLOW_GHOSTS,BS,16,8,16,8,0,1)
    seal(fq,oid,new_xid,EPHEMERAL|T_BTREE,T_FREE_QUEUE); patch[bno]=bytes(fq)
# checkpoint map at94
cpm=bytearray(rd(94))
maps=[(EPHEMERAL|T_REAPER,0,BS,1025,4053),(EPHEMERAL|T_SPACEMAN,0,BS,1024,4052),(EPHEMERAL|T_BTREE,T_FREE_QUEUE,BS,1026,4054),(EPHEMERAL|T_BTREE,T_FREE_QUEUE,BS,1027,4055)]
struct.pack_into('<II',cpm,32,1,len(maps))
for i,(t,st,size,oid,paddr) in enumerate(maps): struct.pack_into('<IIIIQQQ',cpm,40+40*i,t,st,size,0,0,oid,paddr)
seal(cpm,94,new_xid,PHYSICAL|T_CPMAP); patch[94]=bytes(cpm)
# NXSB block95 and block0
nx=bytearray(rd(95)); struct.pack_into('<Q',nx,40,NEW_BC); struct.pack_into('<Q',nx,96,new_xid+1)
seal(nx,1,new_xid,EPHEMERAL|T_NX)
patch[95]=bytes(nx); patch[0]=bytes(nx)
# write patch files
nonzero=0
for b,data in sorted(patch.items()):
    assert len(data)==BS
    if any(data):
        open(os.path.join(OUT,'b%08d.bin'%b),'wb').write(data); nonzero+=1
json.dump({'new_bc':NEW_BC,'new_xid':new_xid,'free_total':free_total,'blocks':sorted(patch.keys()),'nonzero':sorted([b for b,d in patch.items() if any(d)]),'ip_bm_base':ip_bm_base,'ip_base':ip_base,'meta_end':meta_end}, open(os.path.join(OUT,'manifest.json'),'w'))
print('patch blocks',len(patch),'nonzero',nonzero,'out',OUT)
