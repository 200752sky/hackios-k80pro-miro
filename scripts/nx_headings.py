ls=open(r'G:\ios26\work\wifi-work\refs\nx789j-hakios-ios26\docs\fairplay_appstore_guide.md',encoding='utf-8').read().splitlines()
print('total',len(ls))
for i,l in enumerate(ls,1):
    if l.startswith('#'): print(i,l[:160])