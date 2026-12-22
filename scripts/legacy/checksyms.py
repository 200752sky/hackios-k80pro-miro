import struct
N='/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/mach.development.bcm2837.unstripped.noctf'
d=open(N,'rb').read()
magic,_,_,ft,nc,_,_=struct.unpack_from('<IIIIIII',d,0)
print('magic',hex(magic),'filetype',ft,'ncmds',nc,'size',len(d))
off=32;symtab=None
for i in range(nc):
    cmd,cmdsize=struct.unpack_from('<II',d,off)
    if cmd==0x2: symtab=struct.unpack_from('<IIII',d,off+8)
    off+=cmdsize
print('symtab',symtab)
symoff,nsyms,stroff,strsize=symtab
names=[]
for i in range(nsyms):
    at=symoff+i*16
    n_strx,ntype,nsect,ndesc,n_value=struct.unpack_from('<IBBHQ',d,at)
    if n_strx>=strsize: continue
    end=d.find(b'\x00',stroff+n_strx)
    names.append(d[stroff+n_strx:end].decode(errors='replace'))
print('nsyms',len(names))
for s in ('native_source_storage_start','native_ufs_raw_write_at','native_ufs_raw_ready','native_verified_block_root_authorized','native_ram_block_persist_state','miro_log_append','native_ufs_block_reads','corecrypto_kext_start'):
    hits=[n for n in names if s in n]
    print(s,'->',hits[:3])