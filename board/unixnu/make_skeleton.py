#!/usr/bin/env python3
"""Add the iOS 26 / miro-ios26 skeleton to UniXNU without touching the iOS 17 setup."""
import os, shutil, subprocess, sys, tomllib

U = os.environ.get('UNIXNU', os.path.expanduser('~/UniXNU'))
DEV = U + '/devices.toml'
PROFILE = U + '/profiles/os/ios-26.6.2-23G90'
IOS17 = U + '/profiles/os/ipados-17.7.11-21H461/profile.toml'

def sha(p): return subprocess.run(['sha256sum', p], capture_output=True, text=True).stdout.split()[0]
before17 = sha(IOS17)

# 1) backup devices.toml
if not os.path.exists(DEV + '.bak-ios26-skeleton'):
    shutil.copyfile(DEV, DEV + '.bak-ios26-skeleton')
    print('backup: devices.toml.bak-ios26-skeleton')

# 2) append device entry if absent
text = open(DEV, encoding='utf-8').read()
if 'name = "miro-ios26"' in text:
    print('miro-ios26 already present: no change')
else:
    entry = '''

# iOS 26 bring-up skeleton (path A: K90 annibale tree + miro board layer).
# iOS 17 target (ipados-17.7.11-21H461) is kept untouched.
[[device]]
name = "miro-ios26"
repository = "iola1999/hackios-redmi-k90-annibale"
title = "Redmi K80 Pro (miro) - iOS 26 (K90 tree)"
title_zh = "Redmi K80 Pro（miro）— iOS 26（K90 树）"
format = 2
legacy_page = "preserve"
soc = "SM8750"
summary = "Path A skeleton: K90 annibale tree + miro board layer (1440x3200 Novatek panel, Focaltech FT3683 touch, peach WCN 0x110e); iOS 17 target kept"
board = "miro"
os_profile = "ios-26.6.2-23G90"
components = [
  "ArmDTPlatform", "ArmCpu", "SoftwareAES", "ShengUfs", "VirtioMmioBlock", "RamBlock",
  "Adreno830", "AnnibaleMetal", "XnuPrelink", "DarwinBoot", "AppleKeyStoreState"
]
record_state = "experimental"
'''
    open(DEV, 'w', encoding='utf-8').write(text.rstrip('\n') + '\n' + entry)
    print('appended miro-ios26 device entry')

# 3) profile directory
os.makedirs(PROFILE + '/configs', exist_ok=True)
os.makedirs(PROFILE + '/patches/xnu', exist_ok=True)
profile_toml = '''# iOS 26.6.2 (23G90, iPhone18,3) - K90 annibale tree, miro board layer.
# Skeleton created 2026-12-01; TBD fields are filled from the iPhone18,3 BuildManifest / K90 docs.

[os]
name = "ios-26.6.2-23G90"
darwin = "TBD"
xnu_version = "12377"
xnu_revision = "k90-port"
driverkit_tag = "TBD"
trustcache_tag = "TBD"
abi = ["IOGPUFamily", "IOHIDFamily", "IOMobileGraphicsFamily"]

[ipsw]
url = "https://updates.cdn-apple.com/2026SummerFCS/c2f9fa07-0acc-4038-99f4-d7a4b1ac9c06/iPhone18,3_26.6.2_23G90_Restore.ipsw"
product = "iPhone18,3"
version = "26.6.2"
build = "23G90"
device_class = "TBD"
chip_id = "TBD"
board_id = "TBD"
fetch = ["KernelCache", "DeviceTree", "StaticTrustCache", "Cryptex1,SystemTrustCache"]

[ipsw.sha256]
TBD = "TBD"

[kernel.prelink]
tool = "kits/XnuPrelink/emit_prelink.py"
kernel = "out/miro/ios-26.6.2-23G90/miro/kernel/kernel.macho"
kernelcache_sha256 = "TBD"
slide = "-0x1000000"
early_security_init = "TBD"
roots = ["TBD"]

[payload]
text_fixups = []
trust_cache_sha256 = ["TBD"]
'''
open(PROFILE + '/profile.toml', 'w', encoding='utf-8').write(profile_toml)

# 4) config: same XNU feature switches as iOS 17 (kept minimal for now)
cfg = open(U + '/profiles/os/ipados-17.7.11-21H461/configs/ipados.config', encoding='utf-8').read()
open(PROFILE + '/configs/ios26.config', 'w', encoding='utf-8').write(cfg)

# 5) empty patch series placeholder
open(PROFILE + '/patches/xnu/series', 'w', encoding='utf-8').write('')
open(PROFILE + '/README.md', 'w', encoding='utf-8').write('# ios-26.6.2-23G90\n\nSkeleton for the path-A migration (K90 tree + miro board layer). iOS 17 profile is untouched.\n')

# 6) validate
data = tomllib.load(open(DEV, 'rb'))
names = [d.get('name') for d in data.get('device', [])]
assert 'miro-ios26' in names, names[-5:]
assert names.count('miro-ios26') == 1
tomllib.load(open(PROFILE + '/profile.toml', 'rb'))
after17 = sha(IOS17)
print('devices.toml devices:', len(names), '| miro-ios26:', names.count('miro-ios26'))
print('ios17 profile unchanged:', before17 == after17)
print('profile files:', sorted(os.listdir(PROFILE)))
print('SKELETON_OK')