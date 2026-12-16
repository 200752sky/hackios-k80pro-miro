import struct
d=open('/mnt/g/ios26/kernel_kdiag.macho','rb').read()
magic,cput,cs,ft,nc,sz,fl=struct.unpack_from('<IIIIIII',d,0)
off=32; symtab=None; ents=[]
for i in range(nc):
    cmd,cmdsize=struct.unpack_from('<II',d,off)
    if cmd==0x2: symtab=struct.unpack_from('<IIII',d,off+8)
    elif cmd==0x80000035:
        ents.append((struct.unpack_from('<Q',d,off+8)[0], struct.unpack_from('<Q',d,off+16)[0]))
    off+=cmdsize
print('symtab',symtab,'entries',len(ents))
if symtab:
    symoff,nsyms,stroff,strsize=symtab
    names={}
    for i in range(nsyms):
        at=symoff+i*16
        n_strx,ntype,nsect,ndesc,n_value=struct.unpack_from('<IBBHQ',d,at)
        s=d[stroff+n_strx:d.find(b'\x00',stroff+n_strx)].decode(errors='replace')
        if s in ('_arm_static_if_init','_static_if_init','_miro_kc_slide_ret','_miro_fileset_path'):
            print(s,hex(n_value))
