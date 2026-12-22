import struct
def run(path, name):
    d=open(path,'rb').read()
    # top-level header at file 0
    magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII',d,0)
    off=32; segs={}; fix=None
    for i in range(nc):
        cmd,cmdsize=struct.unpack_from('<II',d,off)
        if cmd==0x19:
            sn=d[off+8:off+24].split(b'\x00')[0].decode(errors='replace')
            va,vs,fo,fs=struct.unpack_from('<QQQQ',d,off+24)
            segs[sn]=(va,vs,fo,fs)
        elif cmd==0x80000034:
            fix=struct.unpack_from('<II',d,off+8)
        off+=cmdsize
    print('==',name,'filetype',ft,'segs',list(segs.keys()))
    if not fix: print(' no fixups'); return
    dataoff,datasize=fix
    textVM=segs['__TEXT'][0] if '__TEXT' in segs else None
    if '__LINKEDIT' not in segs: print(' no linkedit'); return
    lev,_,lfo,lfs=segs['__LINKEDIT']
    slide=0  # mh==textVM
    off_in_le=dataoff-lfo
    fixfo=dataoff
    ver,starts_off,imports_off,sym_off,imp_count,imp_fmt,sym_fmt=struct.unpack_from('<7I',d,fixfo)
    base=fixfo+starts_off
    seg_count,=struct.unpack_from('<I',d,base)
    print(' seg_count',seg_count,'imports',imp_count)
    offs=struct.unpack_from('<%dI'%seg_count,d,base+4)
    mh=textVM
    stopped=False
    for si,so in enumerate(offs):
        if so==0: continue
        p=base+so
        size,page_size,pfmt,segoff,max_valid,page_count=struct.unpack_from('<IHHQIH',d,p)
        print(' seg',si,'pfmt',pfmt,'pages',page_count,'segoff',hex(segoff))
        if pfmt!=8:
            print('  STOP: bad format'); stopped=True; break
        starts=struct.unpack_from('<%dH'%page_count,d,p+22)
        for pg,st in enumerate(starts):
            if st==0xFFFF: continue
            if st & 0x8000:
                print('  STOP: MULTI at page',pg); stopped=True; break
            off=st
            while True:
                fo=segoff+pg*page_size+off
                if fo+8>len(d):
                    print('  STOP: chain out of file page',pg,'off',hex(off)); stopped=True; break
                raw,=struct.unpack_from('<Q',d,fo)
                lvl=(raw>>30)&3
                if lvl!=0:
                    print('  STOP: cacheLevel',lvl,'page',pg); stopped=True; break
                nxt=(raw>>51)&0xFFF
                if nxt==0: break
                off+=nxt*4
                if off>=page_size:
                    print('  STOP: chain crosses page, page',pg); stopped=True; break
            if stopped: break
        if stopped: break
    print(' result stopped=',stopped)
run('/mnt/g/ios26/boot26_kernel.macho','pristine boot26 kernel')
run('/mnt/g/ios26/kernel_fixupdiag.macho','nonexistent-diag') if False else None