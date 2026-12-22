from pathlib import Path
miro=Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/osfmk/conf/files.arm64')
mer=Path('/home/g12233/xnu-k90-first/osfmk/conf/files.arm64')
ml={l.split()[0]: l for l in miro.read_text().split(chr(10)) if l.strip() and not l.startswith('#')}
lines=mer.read_text().split(chr(10))
out=[]; changed=0
for l in lines:
    key=l.split()[0] if l.strip() else ''
    if key and key in ml and 'amcc' in key and l != ml[key]:
        out.append(ml[key]); changed+=1
    else:
        out.append(l)
mer.write_text(chr(10).join(out))
print('amcc lines aligned:', changed)