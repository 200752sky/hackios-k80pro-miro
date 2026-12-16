import struct
d=open('/mnt/g/ios26/boot26_kernel.macho','rb').read()
msg_va=0xfffffff0076f0457
pat=struct.pack('<Q',msg_va)
idx=[]; start=0
while True:
    i=d.find(pat,start)
    if i<0: break
    idx.append(i); start=i+1
    if len(idx)>20: break
print('raw qword refs',len(idx),[hex(x) for x in idx])
low=struct.pack('<I',msg_va & 0xFFFFFFFF)
idx2=[]; start=0
while True:
    i=d.find(low,start)
    if i<0: break
    idx2.append(i); start=i+1
    if len(idx2)>30: break
print('low32 refs',len(idx2),[hex(x) for x in idx2[:15]])
# also look for file string refs
fs=b'corecrypto_kext.c'
j=d.find(fs); print('file string off',hex(j))
# scan for qword that is page+off referencing msg page via adrp+ldr patterns: find ldr with adrp
# skip