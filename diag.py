import struct
src='/mnt/g/ios26/kernel_tramp3.macho'
dst='/mnt/g/ios26/kernel_diag.macho'
d=bytearray(open(src,'rb').read())
def parse(d, base):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', d, base)
    off=base+32; segs=[]; ents=[]
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II', d, off)
        if cmd==0x19:
            va,vs,fo,fs=struct.unpack_from('<QQQQ', d, off+24)
            prot=struct.unpack_from('<I', d, off+60)[0]
            segs.append((va,vs,fo,fs,prot))
        elif cmd==0x80000035:
            vmaddr,fileoff=struct.unpack_from('<QQ', d, off+8)
            ents.append((vmaddr,fileoff))
        off+=cmdsize
    return segs,ents
segs,ents=parse(d,0)
msg=b'Invalid kernel stack pointer (probable corruption or early boot).'
idx=bytes(d).find(msg)
print('msg file off',hex(idx) if idx>=0 else -1)
msg_va=None
allmap=[]
for va,vs,segfo,fs,prot in segs: allmap.append((segfo,fs,va))
for vm,f in ents:
    s2,_=parse(d,f)
    for va,vs,segfo,fs,prot in s2: allmap.append((segfo,fs,va))
for segfo,fs,va in allmap:
    if segfo<=idx<segfo+fs:
        msg_va=va+(idx-segfo); break
print('msg_va',hex(msg_va) if msg_va else None)
# locate sleh_invalid_stack
sym=0xfffffff00a9b7d1c
kern_entry=[e for e in ents if e[0]==0xfffffff007584000][0]
ksegs,_=parse(d,kern_entry[1])
tgt_fo=None
for va,vs,segfo,fs,prot in ksegs:
    if va<=sym<va+fs:
        tgt_fo=segfo+(sym-va); break
print('sleh file off',hex(tgt_fo))
stub_va=sym
def adrp(rd, target, pc):
    imm=((target>>12)-(pc>>12))
    immlo=imm & 3
    immhi=(imm>>2) & 0x7FFFF
    return 0x90000000 | (immlo<<29) | (immhi<<5) | rd
def add_imm(rd, rn, imm):
    return 0x91000000 | ((imm & 0xFFF)<<10) | (rn<<5) | rd
def b_word(target, pc):
    return 0x14000000 | (((target-pc)>>2)&0x3FFFFFF)
panic_fn=0xfffffff00b0a23e4
code=bytearray()
def emit(w): code.extend(struct.pack('<I',w))
def emit64(w): code.extend(struct.pack('<Q',w))
pc=stub_va
emit(0xF9000001)  # str x1,[x0]
emit(0xF9000402)  # str x2,[x0,#8]
emit(adrp(9, msg_va, pc+8))
emit(add_imm(9,9,msg_va & 0xFFF))
emit(0xAA0003E1)  # mov x1,x0
emit(0xAA0903E0)  # mov x0,x9
emit(b_word(panic_fn, pc+24))
print('stub',code.hex())
d[tgt_fo:tgt_fo+len(code)]=code
open(dst,'wb').write(bytes(d))
print('patched diag, wrote',dst)