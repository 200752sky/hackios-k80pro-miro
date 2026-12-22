#!/usr/bin/env python3
import re
P = '/home/g12233/ref-hackios-redmi-k90-annibale/hackios-xnu-kernel/xnuloader/platform_private.h'
s = open(P, encoding='utf-8').read()
if 'platform_miro' not in s:
    block = '''
/*
 * miro (REDMI K80 Pro, SM8750): same SoC layout as annibale (GIC 0x16000000/0x16080000,
 * 0x40000 redistributor stride, PSCI smc), framebuffer base 0xFC800000 (splash region in
 * the merged device tree). See G:/ios26/J123_FACTS.md for the device-tree measurements.
 */
static const struct platform platform_miro = {
\t.name = "miro", .io_base = 0x00400000, .io_size = 0x3FC00000,
\t.gic_dist = 0x16000000, .gic_redist = 0x16080000,
\t.gic_redist_size = 0x200000, .gic_redist_stride = 0x40000,
\t.uart = 0, .log_other_cpu = 1,
\t.cores = 8, .core_mpidr = {0, 0x100, 0x200, 0x300, 0x400, 0x500, 0x10000, 0x10100},
\t.small_cores = 0x3f,
\t.fb_base = 0xFC800000,
};
'''
    anchor = 'static const struct platform *const platforms[] = {'
    assert anchor in s
    s = s.replace('};\n\n/*\n * The devices the loader knows', block + '\n};\n\n/*\n * The devices the loader knows', 1) if False else s
    # insert the struct right before the platforms[] comment block
    marker = '/*\n * The devices the loader knows'
    assert marker in s
    s = s.replace(marker, block + '\n' + marker, 1)
    s = s.replace('\t&platform_annibale,\n};', '\t&platform_annibale,\n\t&platform_miro,\n};', 1)
    open(P, 'w', encoding='utf-8').write(s)
    print('platform_miro added to loader')
else:
    print('platform_miro already present')

# miro.conf values
C = '/home/g12233/ref-hackios-redmi-k90-annibale/hackios-xnu-kernel/common/devices/miro.conf'
c = open(C, encoding='utf-8').read()
repl = {
    r'^NAME=.*$': 'NAME="Redmi K80 Pro (miro)"',
    r'^SOC=.*$': 'SOC="Qualcomm SM8750 (Snapdragon 8 Elite)"',
    r'^UEFI_TARGET=.*$': 'UEFI_TARGET=miro',
    r'^DTB=.*$': 'DTB=/mnt/g/ios26/device/miro-merged.dtb',
    r'^FD_BASE=.*$': 'FD_BASE=0xA7100000              # SM8750 UEFI load region (Resources/Configs/miro.toml + MemoryMapLib)',
    r'^FD_SIZE=.*$': 'FD_SIZE=0x300000',
    r'^PAYLOAD_BASE=.*$': 'PAYLOAD_BASE=0xF0000000         # kernel + images container (free RAM in the memory map)',
    r'^FB_BASE=.*$': 'FB_BASE=0xFC800000              # framebuffer base the UEFI reports (splash region)',
    r'^LOADER_CFLAGS=.*$': 'LOADER_CFLAGS="-DDIRECT_PHONE_PLAT"',
    r'^BOOTARGS=.*$': 'BOOTARGS="touchscreen=2 cpus=8"',
}
for pat, val in repl.items():
    c, n = re.subn(pat, lambda m: val, c, count=1, flags=re.M)
    assert n == 1, pat
# add PAYLOAD_CAP after PAYLOAD_BASE if missing
if 'PAYLOAD_CAP' not in c:
    c = c.replace('PAYLOAD_BASE=0xF0000000         # kernel + images container (free RAM in the memory map)',
                  'PAYLOAD_BASE=0xF0000000         # kernel + images container (free RAM in the memory map)\nPAYLOAD_CAP=0x03700000          # strict BootShim/mkxnuimg container cap', 1)
open(C, 'w', encoding='utf-8').write(c)
print('miro.conf filled')
print(c[:800])