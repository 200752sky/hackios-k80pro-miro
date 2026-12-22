#!/usr/bin/env python3
"""Create Platforms/Xiaomi/miroPkg in the Mu-Silicium tree from annibalePkg (K90)."""
import os, re, shutil, uuid, glob

M = '/home/g12233/mu-silicium-miro'
SRC = M + '/Platforms/Xiaomi/annibalePkg'
DST = M + '/Platforms/Xiaomi/miroPkg'
DEV = '/mnt/g/ios26/device'

if os.path.exists(DST):
    shutil.rmtree(DST)
shutil.copytree(SRC, DST)
print('copied annibalePkg -> miroPkg')

# rename the three platform files
for ext in ('.dsc', '.dec', '.fdf'):
    shutil.move(DST + '/annibale' + ext, DST + '/miro' + ext)

# text replacements in every text file
names = ['annibale.dsc', 'annibale.dec', 'annibale.fdf', 'DeviceBuild.py', 'Source.txt',
         'Include/RAW.inc', 'Include/DXE.inc', 'Include/APRIORI.inc', 'Include/RAW.inc']
for rel in names:
    p = os.path.join(DST, rel)
    if not os.path.exists(p): continue
    s = open(p, encoding='utf-8', errors='replace').read()
    s = s.replace('annibalePkg', 'miroPkg').replace('annibale', 'miro')
    open(p, 'w', encoding='utf-8').write(s)
print('renamed references annibale -> miro')

# FDT blob: the miro merged tree
fb = DST + '/FdtBlob'
for f in glob.glob(fb + '/*.dtb'):
    os.remove(f)
shutil.copyfile(DEV + '/miro-merged.dtb', fb + '/sm8750-xiaomi-miro.dtb')
open(fb + '/Source.txt', 'w', encoding='utf-8').write(
    'sm8750-xiaomi-miro.dtb\n'
    'source: miro vendor_boot_a base DT (Sun v2 SoC) + dtbo_a overlay, merged with fdtoverlay;\n'
    'extracted read-only from the phone on 2026-12-01 (see G:/ios26/J123_FACTS.md)\n')
print('FdtBlob -> sm8750-xiaomi-miro.dtb')

# panel XML: our 120 Hz miro panel
panel_src = DEV + '/miro-panel-120hz.xml'
panel_dst = DST + '/RawFiles/Panel_miro_o11u_42_02_0b_dsc_cmd.xml'
shutil.copyfile(panel_src, panel_dst)
print('RawFiles -> Panel_miro_o11u_42_02_0b_dsc_cmd.xml')

# RAW.inc: vendor references keep pointing at Binaries/annibale (the only vendor binaries we have);
# replace the K90 panel entry with the miro panel inside miroPkg.
p = DST + '/Include/RAW.inc'
s = open(p, encoding='utf-8', errors='replace').read()
s = s.replace('Binaries/miro/', 'Binaries/annibale/')
old_panel = '''  FILE FREEFORM = 1A395579-C8E8-4C59-8EC8-7A360AE70F74 {
    SECTION UI = "Panel_xiaomi_p11_42_0d_0a_dsc_cmd.xml"
    SECTION RAW = miroPkg/RawFiles/Panel_xiaomi_p11_42_0d_0a_dsc_cmd.xml
  }'''
new_panel = '''  FILE FREEFORM = 6A3C1F42-9B7E-4C1D-8E55-2C0B9D4A7F11 {
    SECTION UI = "Panel_miro_o11u_42_02_0b_dsc_cmd.xml"
    SECTION RAW = miroPkg/RawFiles/Panel_miro_o11u_42_02_0b_dsc_cmd.xml
  }'''
assert old_panel in s, 'K90 panel entry not found in RAW.inc'
s = s.replace(old_panel, new_panel)
open(p, 'w', encoding='utf-8').write(s)
print('RAW.inc panel entry replaced')

# DSC: platform identity, display, SMBIOS
p = DST + '/miro.dsc'
s = open(p, encoding='utf-8').read()
def sub(old, new):
    global s
    assert old in s, old
    s = s.replace(old, new, 1)
sub('PLATFORM_NAME                  = miro', 'PLATFORM_NAME                  = miro')
sub('PLATFORM_GUID                  = FA3B7E2A-4F73-4C78-BBF2-1D8E292FFBD7',
    'PLATFORM_GUID                  = ' + str(uuid.uuid4()).upper())
sub('OUTPUT_DIRECTORY               = Build/miroPkg', 'OUTPUT_DIRECTORY               = Build/miroPkg')
sub('USE_CUSTOM_DISPLAY_DRIVER      = 0', 'USE_CUSTOM_DISPLAY_DRIVER      = 1')
sub('gSiliciumPkgTokenSpaceGuid.PcdFrameBufferWidth|1156', 'gSiliciumPkgTokenSpaceGuid.PcdFrameBufferWidth|1440')
sub('gSiliciumPkgTokenSpaceGuid.PcdFrameBufferHeight|2510', 'gSiliciumPkgTokenSpaceGuid.PcdFrameBufferHeight|3200')
sub('gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemManufacturer|"Xiaomi"', 'gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemManufacturer|"Xiaomi"')
sub('gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemRetailModel|"miro"', 'gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemRetailModel|"miro"')
open(p, 'w', encoding='utf-8').write(s)
print('miro.dsc updated')

# Resources: config + dtb
cfg = M + '/Resources/Configs/miro.toml'
shutil.copyfile(M + '/Resources/Configs/annibale.toml', cfg)
shutil.copyfile(DEV + '/miro-merged.dtb', M + '/Resources/DTBs/miro.dtb')
print('Resources/Configs/miro.toml + Resources/DTBs/miro.dtb written')
print('MIROPkg_OK')