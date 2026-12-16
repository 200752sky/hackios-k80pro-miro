a=[l for l in open('/mnt/g/ios26/work/GOOD_mods.txt').read().splitlines() if l]
b=[l for l in open('/mnt/g/ios26/work/CUR_mods.txt').read().splitlines() if l]
def key(l):
    p=l.split('|'); return (p[0] or p[1].upper())
sa={key(x) for x in a}; sb={key(x) for x in b}
print('GOOD files', len(a), 'CUR files', len(b))
print('only GOOD:', sorted(sa-sb))
print('only CUR :', sorted(sb-sa))
# same-name size diffs
da={key(x):x for x in a}; db={key(x):x for x in b}
print('--- size diffs on common names ---')
for k in sorted(sa&sb):
    sa_=int(da[k].split('|')[3],16); sb_=int(db[k].split('|')[3],16)
    if sa_!=sb_: print(f'  {k:28s} {sa_:#x} -> {sb_:#x}')
