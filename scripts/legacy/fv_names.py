import struct, lzma, uuid, os

def fv_files(d, base=0, fvlen=None, hdrlen=None):
    if fvlen is None: fvlen=struct.unpack_from('<Q',d,base+0x20)[0]
    if hdrlen is None: hdrlen=struct.unpack_from('<H',d,base+0x30)[0]
    ext=struct.unpack_from('<H',d,base+0x34)[0]
    if ext:
        esz=struct.unpack_from('<I',d,base+ext+16)[0]; start=base+((ext+esz+7)//8*8)
    else: start=base+((hdrlen+7)//8*8)
    off=start; end=base+fvlen; out=[]
    while off+24<=end:
        t=d[off+18]
        if t==0xFF: break
        sz=d[off+20]|(d[off+21]<<8)|(d[off+22]<<16)
        if sz<24 or off+sz>end: break
        out.append({'off':off,'size':sz,'type':t,'guid':str(uuid.UUID(bytes_le=d[off:off+16])).upper(),'raw':d[off:off+sz]})
        off=(off+sz+7)//8*8
    return out

def secs(raw,hsz=24):
    p=hsz; out=[]
    while p+4<=len(raw):
        s=struct.unpack_from('<I',raw,p)[0]; ss=s&0xFFFFFF; st=(s>>24)&0xFF
        if ss<4 or p+ss>len(raw): break
        out.append((st,raw[p+4:p+ss])); p=(p+ss+3)&~3
    return out

def uiname(raw):
    for st,data in secs(raw):
        if st==0x15:
            try: return data.decode('utf-16-le').split(chr(0))[0]
            except: return None
    return None

for label,path in [('GOOD','/mnt/g/ios26/work/good_fvmain.bin'),('CUR','/mnt/g/ios26/work/cur_fvmain.bin')]:
    d=open(path,'rb').read()
    b=d.find(b'_FVH')-0x28
    files=fv_files(d,b)
    nl=[]
    for f in files:
        n=uiname(f['raw'])
        nl.append((n,f['guid'],f['type'],f['size']))
    print(f'== {label}: {len(nl)} files')
    open(f'/mnt/g/ios26/work/{label}_mods.txt','w').write('\n'.join(f'{n}|{g}|{t:x}|{s:x}' for n,g,t,s in nl))
    if label=='GOOD':
        for n,g,t,s in nl:
            if n and ('UNI' in n.upper() or 'WDT' in n.upper() or 'TEST' in n.upper()):
                print('   special:', n,g,hex(t),hex(s))
