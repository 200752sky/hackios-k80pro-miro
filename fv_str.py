import os
W='/mnt/g/ios26/work'
for n in ['good_fvmain.bin','cur_fvmain.bin']:
    p=os.path.join(W,n)
    if not os.path.exists(p): print(n,'missing'); continue
    d=open(p,'rb').read()
    print('==',n,len(d))
    for s in [b'unixnu.toml',b'kernel.macho',b'Payloads',b'UniXNU',b'unixnu',b'BOOTAA64',b'\\EFI\\',b'DarwinBoot',b'Payload']:
        i=d.find(s)
        print(f'   {s!r:18} {("@"+hex(i)) if i>=0 else "absent"}  count={d.count(s)}')
