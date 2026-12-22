#!/usr/bin/env python3
"""Extract miro (Redmi K80 Pro) hardware facts into a portable profile + asset bundle.

Reads only local project sources; never touches the phone. Output:
  ios26/miro_hw_profile.json   machine readable facts with source references
  ios26/assets/*               copies of the files a K90-tree port needs
"""
import json, os, re, shutil

WS = os.path.dirname(os.path.abspath(__file__))
OUT_ASSETS = os.path.join(WS, 'assets')
REPO = '/home/g12233/miroboard-26'
DLV = '/home/g12233/deliver-20261130-final'

def read(p):
    try:
        return open(p, 'r', errors='replace').read()
    except Exception:
        return ''

def grab(pat, text, cast=None):
    m = re.search(pat, text)
    if not m: return None
    v = m.group(1)
    return cast(v) if cast else v

profile = {'board': {'name': 'miro', 'vendor': 'Xiaomi', 'model': 'Redmi K80 Pro',
                     'soc': 'SM8750 (sun)', 'k90_sibling': 'annibale'}}

# ---- display: DTS panel timing + splash + GOP geometry --------------------
dts = read(REPO + '/dts/miro.dts') or read(DLV + '/miro.dts')
dt = {}
for key, pat in [('panel_width', r'panel-width\s*=\s*<(\d+)>'),
                 ('panel_height', r'panel-height\s*=\s*<(\d+)>'),
                 ('panel_framerate', r'panel-framerate\s*=\s*<(\d+)>'),
                 ('h_front_porch', r'h-front-porch\s*=\s*<(\d+)>'),
                 ('h_back_porch', r'h-back-porch\s*=\s*<(\d+)>'),
                 ('h_pulse_width', r'h-pulse-width\s*=\s*<(\d+)>'),
                 ('v_front_porch', r'v-front-porch\s*=\s*<(\d+)>'),
                 ('v_back_porch', r'v-back-porch\s*=\s*<(\d+)>'),
                 ('v_pulse_width', r'v-pulse-width\s*=\s*<(\d+)>')]:
    v = grab(pat, dts, int)
    if v is not None: dt[key] = v
profile['display'] = {
    'sources': {'dts': 'miro.dts panel-120hz', 'panel_driver': 'drivers/PaganiPanel/PaganiPanel.cpp',
                'gop_path': 'drivers/NativeMobileDisplay/NativeLegacyDisplay.cpp',
                'boot_args': 'sheng-fb-geometry/pitch/vsync'},
    'panel_timing_120hz': dt,
    'mdp_base': '0xae00000', 'dispcc_base': '0xaf00000',
    'dsi_controller': {'base': '0xae94000', 'size': '0x1000',
                       'note': 'PaganiPanel probes this window; K90 annibale has mdss_dsi_ctrl0@ae94000 too'},
    'splash_region': {'base': '0xfc800000', 'size': '0x2b00000',
                      'note': 'same address/size as K90 splash_memory'},
    'gop_framebuffer': {'width': 1440, 'height': 3200, 'stride': 5760,
                        'note': 'boot args sheng-fb-geometry=1440x3200 sheng-fb-pitch=5760'},
    'dsi_command_window': {'test_pattern': '0x15c', 'long_packet': '0x17c', 'dma_ctrl': '0x3c',
                           'lane_status': '0x390', 'dma_len': '0x4c', 'dma_trigger': '0x90',
                           'irq_status': '0x110', 'reset': '0x1ec',
                           'source': 'PaganiPanel.cpp dcs_write_dbv()'},
    'brightness': {'cmd': '0x51 (DCS set brightness)', 'default': 'PAGANI_BRIGHTNESS_DEFAULT',
                   'source': 'PaganiPanel.cpp / OriginalBacklightABI.h'},
    'panel_power_rails': {'note': 'miro uses the reference PMIC votes; extract from PaganiPanel probe logs / pmic vote tables before porting'}}

# ---- touch: PaganiPeripherals.h -------------------------------------------
pp = read(REPO + '/package/PaganiPeripherals.h') or read(REPO + '/package.copy-20261106/PaganiPeripherals.h')
def num(name):
    return grab(r'#define\s+' + name + r'\s+([0-9]+)', pp, int)
touch = {
    'controller': 'Focaltech FT3683G (fts)',
    'sources': 'drivers/PaganiInput/PaganiInput.cpp, package/PaganiPeripherals.h',
    'se_base': '0xa90000 (QUP SE; wrapper 0xac0000)',
    'smmu': {'base': '0x15000000', 'size': '0x100000', 'sid': '0xa3'},
    'spi_pins': {'note': 'PAGANI_TOUCH_PINS {48,49,50,51} = MOSI,MISO,CLK,CS (K90 goodix uses 41/40/42/43)',
                 'pins': [48, 49, 50, 51], 'drives': [2, 1, 2, 1] },
    'reset_gpio': num('PAGANI_TOUCH_RESET') or 161,
    'irq_gpio': num('PAGANI_TOUCH_ATTN') or 162,
    'reset_ms': num('PAGANI_TOUCH_RESET_MS') or 10,
    'startup_ms': num('PAGANI_TOUCH_STARTUP_MS') or 100,
    'spi_hz': num('PAGANI_TOUCH_HZ') or 19000000,
    'cs_delay': num('PAGANI_TOUCH_CS_DELAY') or 50,
    'rails': {'vdd': 'ldob4 1800 mV (vrm 0x40800)', 'vcc': 'ldob16 3100 mV (vrm 0x41900)'},
    'rsc': {'base': '0x16520000', 'size': '0x10000'},
    'edge_pixels': num('PAGANI_TOUCH_EDGE_PIXELS') or 48,
}
profile['touch'] = touch

# ---- wifi / pcie / mhi: GPIOs and BAR handling ----------------------------
wb = read(REPO + '/drivers/PaganiWifi/WifiBringup.cpp')
mhi_priv = read(REPO + '/drivers/PaganiWifi/MiroMhi/miro_mhi_private.h')
profile['wifi'] = {
    'chip': 'Qualcomm WCN7850 (FastConnect 7800, Wi-Fi 7); miro DT node name peach (K90: kiwi)',
    'sources': 'drivers/PaganiWifi/WifiBringup.cpp, drivers/PaganiWifi/MiroMhi/*, WifiRddm.c',
    'pins': {'dev_sol': 203, 'host_sol': 202, 'clkreq': 103, 'wlan_en': 16,
             'sw_ctrl': 18, 'wlan_sw_ctrl': 19,
             'note': 'same TLMM numbers as K90 annibale (wlan-en 16, sw-ctrl 18/19, clkreq 103); bt_en = pm8550ve gpio3 (K90: pm8550ve_f gpio3)'},
    'pcie': {'ctrl': 'PCIe RC0 (miro: /soc/pcie@1c00000)',
             'parf': '0x1c00000', 'phy': '0x1c06000', 'dm_core': '0x40000000',
             'elbi': '0x40000000+0xf20', 'iatu': '0x40000000+0x1000',
             'clock_controller': '0x100000', 'pin_regs': '0xf100000',
             'note': 'from MiroMhi/miro_mhi_private.h survey comment; identical layout to K90 annibale PCIe0' },
    'bar0': {'size': '2 MiB (BAR value mask 0xffe00004)',
             'handling': 'sized and placed in the host mem window by WifiBringup.cpp stage 4, then mapped' },
    'mhi': {'registers': 'MHI/ELBI windows reached through the BAR0 mapping; wake doorbell written from the kernel side',
            'firmware': 'WCN7850 bdwlan.bin/regdb.bin/m3/phy_ucode from miro modem_a (extract before porting)'},
    'power': {'sequence': 'WLAN_EN -> BT_EN -> PERST release -> LTSSM enable; rails L1F/L3G/S1D votes',
              'source': 'WifiBringup.cpp / PaganiWifi.cpp N743/N744'}
}

# ---- reuse map: what comes from K90 for free ------------------------------
profile['reuse_from_k90'] = {
    'platform': 'SM8750 GICv3/ITS, arch timer, PSCI/SMP, UFS HC, apps_smmu, APFS engine, darwin_nvram, panic write-out',
    'gpu': 'Adreno 830 + AnnibaleMetal/Mesa freedreno path (K90 already at 120 Hz desktop)',
    'wifi': 'wifi/lx (LinuxKPI) + ath12k (Linux 7.0.14) + lx_pci.c/lx_mac80211.c + Apple80211 bridge + boot params pcie=10 pcie_power=1 wifi_mlo=1 wifi_station=1',
    'loader': 'hackios-xnu-kernel/xnuloader + Mu-Silicium UEFI (needs a miro PlatformPkg: DTB + panel XML + memory map)',
    'userland': 'hackios-xnu-userland (boot/init, inject libs, TrollStore) - chip independent',
    'docs': 'docs/progress/*, docs/analysis/annibale-hw-map.md as the porting checklist pattern',
}

profile['miro_only'] = {
    'display': 'panel 1440x3200@120 (K90 P11 is 1156x2510 cmd-mode) -> new panel XML + DSI timing + power rails',
    'touch': 'Focaltech FT3683G over SPI (K90 is Goodix) -> new kernel touch driver + userland input service mapping',
    'wifi': 'confirm same WCN7850 variant (peach vs kiwi) and firmware set from miro modem_a; if identical, ath12k table reuse is direct',
    'uefi': 'miro PlatformPkg: GIC/uart/memory map/panel/splash from miro DTB (K90 pkg is annibalePkg)',
    'buttons/panel power/haptics/battery': 'board-specific GPIO/PMIC tables to port',
}

os.makedirs(OUT_ASSETS, exist_ok=True)
copies = {
    REPO + '/dts/miro.dts': 'miro.dts',
    REPO + '/package.copy-20261106/PaganiPeripherals.h': 'PaganiPeripherals.h',
    REPO + '/drivers/PaganiPanel/PaganiPanel.cpp': 'PaganiPanel.cpp',
    REPO + '/drivers/PaganiInput/PaganiInput.cpp': 'PaganiInput.cpp',
    REPO + '/drivers/NativeMobileDisplay/NativeLegacyDisplay.cpp': 'NativeLegacyDisplay.cpp',
    REPO + '/drivers/PaganiWifi/MiroMhi/miro_mhi_private.h': 'miro_mhi_private.h',
    REPO + '/drivers/PaganiWifi/MiroMhi/miro_glue.c': 'miro_glue.c',
    REPO + '/drivers/PaganiWifi/WifiBringup.cpp': 'WifiBringup.cpp',
    DLV + '/miro.dts': 'issued-miro.dts',
}
manifest = {}
for src, dst in copies.items():
    if os.path.exists(src):
        shutil.copyfile(src, os.path.join(OUT_ASSETS, dst))
        manifest[dst] = src
    else:
        manifest[dst] = None
profile['asset_bundle'] = {'dir': 'ios26/assets', 'files': manifest}

json.dump(profile, open(os.path.join(WS, 'miro_hw_profile.json'), 'w'), indent=2, ensure_ascii=False)
print('wrote miro_hw_profile.json; assets:', sum(1 for v in manifest.values() if v), '/', len(manifest))
print('panel timing:', json.dumps(dt))
print('touch:', touch['controller'], 'reset', touch['reset_gpio'], 'irq', touch['irq_gpio'], 'pins', touch['spi_pins']['pins'])
print('wifi pins:', profile['wifi']['pins'])