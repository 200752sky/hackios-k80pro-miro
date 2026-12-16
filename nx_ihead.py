import os
p=r'G:\ios26\work\wifi-work\refs\nx789j-hakios-ios26\docs\icloud_apns_guide.md'
ls=open(p,encoding='utf-8').read().splitlines()
print('total',len(ls))
for i,l in enumerate(ls,1):
    if l.startswith('#'): print(i,l[:160])
print('---first 60---')
print('\n'.join(ls[:60]))