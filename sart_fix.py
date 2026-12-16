from pathlib import Path
f=Path('/home/g12233/xnu-k90-first/osfmk/arm/pmap/pmap.c')
s=f.read_text()
anchor='#include <pexpert/device_tree.h>'
assert anchor in s
ins=('#if !defined(XNU_MONITOR_ANS2_SART)' + chr(10) +
     '/* Public source omits the SART DMA filter on non-Apple SoCs. */' + chr(10) +
     'static inline void sart_bootstrap(void)' + chr(10) +
     '{' + chr(10) + '}' + chr(10) + '#endif' + chr(10) + chr(10))
if 'static inline void sart_bootstrap' not in s or s.count('sart_bootstrap(void)') < 2:
    s=s.replace(anchor, ins+anchor,1)
    f.write_text(s); print('sart stub added')
else: print('already present')