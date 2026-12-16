import struct
FIN='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/kernel/kernel.macho'
REF='/home/g12233/UniXNU-main/out/ipsw/23F84/kernelcache.decompressed'
def parse(dd, base):
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII', dd, base)
    off=base+32; segs=[]; ents=[]; syms=[]
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II', dd, off)
        if cmd==0x19:
            name=dd[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
            va,vs,fo,fs=struct.unpack_from('<QQQQ', dd, off+24); segs.append((name,va,vs,fo,fs))
        elif cmd==0x80000035:
            vm,fo2=struct.unpack_from('<QQ',dd,off+8)
            eid_off=struct.unpack_from('<I',dd,off+24)[0]
            eid=dd[off+eid_off:].split(b'\x00')[0].decode(errors='replace')
            ents.append((eid,vm,fo2))
        elif cmd==0x2:
            syms.append(struct.unpack_from('<IIII',dd,off+8))
        off+=cmdsize
    return segs,ents,syms
fin=open(FIN,'rb').read(); ref=open(REF,'rb').read()
fsegs,fents,fsyms=parse(fin,0)
rsegs,rents,rsyms=parse(ref,0)
print('final entries',len(fents),'ref entries',len(rents),'final symtabs',len(fsyms),'ref symtabs',len(rsyms))
pc=0xfffffff00a709f00
def find_entry(dd,segs,ents,va):
    for eid,vm,fo2 in ents:
        s2,_,_=parse(dd,fo2)
        for name,sva,vs,fo,fs in s2:
            if sva<=va<sva+vs: return eid,(name,sva,vs,fo,fs)
    return None,None
eid,seg=find_entry(fin,fsegs,fents,pc)
print('final pc in entry',eid,'seg',seg[0] if seg else None)
reid,rseg=find_entry(ref,rsegs,rents,pc - (0))
print('check ref directly contains pc?',rseg)