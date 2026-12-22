import struct
d=bytearray(open('/mnt/g/ios26/boot26_kernel.macho','rb').read())
def parse(d, base):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', d, base)
    off=base+32; segs=[]; ents=[]
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II', d, off)
        if cmd==0x19:
            name=d[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
            va,vs,fo,fs=struct.unpack_from('<QQQQ', d, off+24)
            prot=struct.unpack_from('<I',d,off+60)[0]
            segs.append((name,va,vs,fo,fs,prot))
        elif cmd==0x80000035:
            vmaddr,fileoff=struct.unpack_from('<QQ', d, off+8)
            ents.append((vmaddr,fileoff))
        off+=cmdsize
    return segs,ents
segs,ents=parse(d,0)
kern_entry=[e for e in ents if e[0]==0xfffffff007584000][0]
ksegs,_=parse(d,kern_entry[1])
# find zero cave in __TEXT_EXEC tail
cave=None
for name,va,vs,fo,fs,prot in ksegs:
    if name!='__TEXT_EXEC': continue
    blob=d[fo:fo+fs]
    run=0; start=0
    for i,b in enumerate(blob):
        if b==0:
            if run==0: start=i
            run+=1
            if run>=0x200: cave=(va+start, fo+start); break
        else: run=0
    break
print('cave',[hex(x) for x in cave])
cave_va,cave_fo=cave
fmt=b'miro-diag: static_ifinit slot0=%016llx slot1=%016llx\n\x00'
fmt_va=cave_va+0x100
stub_va=cave_va
slots_va=0xfffffff00c51ba90
panic=0xfffffff00b093dd0
def adrp(rd,target,pc):
    imm=((target>>12)-(pc>>12))
    return 0x90000000|((imm&3)<<29)|(((imm>>2)&0x7FFFF)<<5)|rd
def addi(rd,rn,imm): return 0x91000000|((imm&0xFFF)<<10)|(rn<<5)|rd
def bw(t,p): return 0x14000000|(((t-p)>>2)&0x3FFFFFF)
code=bytearray(); pc=stub_va
def e(w): code.extend(struct.pack('<I',w))
e(adrp(9,slots_va,pc)); e(addi(9,9,slots_va & 0xFFF))
e(0xF9400121)
e(0xF9400522)
e(adrp(0,fmt_va,pc+12)); e(addi(0,0,fmt_va & 0xFFF))
e(bw(panic,pc+20))
print('stub len',len(code))
d[cave_fo:cave_fo+len(code)]=bytes(code)
d[cave_fo+0x100:cave_fo+0x100+len(fmt)]=fmt
# patch arm_static_if_init entry
target=0xfffffff00a9acce4
tfo=None
for name,va,vs,fo,fs,prot in ksegs:
    if va<=target<va+fs: tfo=fo+(target-va); break
print('patch fo',hex(tfo))
imm=((stub_va-target)>>2)&0x3FFFFFF
struct.pack_into('<I',d,tfo,0x14000000|imm)
open('/mnt/g/ios26/kernel_siffdiag.macho','wb').write(bytes(d))
print('wrote kernel_siffdiag')