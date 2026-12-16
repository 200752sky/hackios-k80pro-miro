from pathlib import Path
f=Path('/home/g12233/xnu-k90-first/osfmk/conf/files.arm64')
s=f.read_text()
s=s.replace('osfmk/arm64/amcc_rorgn_ppl.c optional nos_arm_asm config_pmap_ppl'+chr(10), 'osfmk/arm64/amcc_rorgn_ppl.c optional nos_arm_asm config_pmap_ppl apple_amcc'+chr(10))
s=s.replace('osfmk/arm64/amcc_rorgn_ppl_amcc.c optional nos_arm_asm config_pmap_ppl'+chr(10), 'osfmk/arm64/amcc_rorgn_ppl_amcc.c optional nos_arm_asm config_pmap_ppl apple_amcc'+chr(10))
f.write_text(s)
print('amcc guarded')