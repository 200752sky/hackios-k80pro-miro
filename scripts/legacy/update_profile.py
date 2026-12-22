#!/usr/bin/env python3
import json
W = '/mnt/c/Users/G12233/Documents/deepseek-harness/default-workspace/_wifi/ios26'
p = W + '/miro_hw_profile.json'
d = json.load(open(p))
d['j123_facts'] = {
  'date': '2026-12-01 (device read-only, adb root)',
  'soc': {'soc_id': 618, 'machine': 'SUN', 'revision': '2.0', 'dt_model': 'Qualcomm Technologies, Inc. Miro based on SM8750', 'base_dtb': 'Sun v2 SoC (vb_02)'},
  'wifi': {'vendor_device': '17cb:110e (peach)', 'probe_family': 'QCC2072 (window reg 0x3278)', 'firmware_dir': '/vendor/firmware_mnt/image/peach/',
           'files': ['amss20.bin', 'bd_p81.elf', 'bdwlan.e01..', 'aux_ucode20.elf', 'Data20.msc'], 'bdf': 'bd_p81.elf',
           'k90_contrast': 'kiwi 17cb:1107, window 0x310c, bd_p11.elf', 'verdict': 'same WCN7850/peach family; ath12k reusable, device id/window/firmware/BDF must change'},
  'panel': {'node': 'qcom,mdss_dsi_o11u_42_02_0b_dsc_cmd', 'type': 'cmd mode + DSC 1.2', 'resolution': [1440, 3200],
            'timings_hz': [120, 90, 60], 'timing_120hz': {'hfp': 8, 'hbp': 8, 'hpw': 12, 'vfp': 16, 'vbp': 6, 'vpw': 14, 'clk_hz': 1200000000},
            'dsc': {'slice': [720, 20], 'version': '1.2', 'bpp': 8, 'bpc': 10}, 'reset_gpio': 98, 'esd_gpio': 87,
            'panel_id': '0x4f313155 0x42020a (O11U)', 'brightness': {'ctrl': 'dcs 0x51', 'max': 16383, 'init': 614},
            'uefi_xml': 'G:/ios26/device/miro-panel-120hz.xml (1440x3200 @120Hz, 139 init cmds)'},
  'touch': {'controller': 'Focaltech FT3683', 'bus': 'SPI a88000 (19 MHz, 4-wire)', 'irq_gpio': 162, 'reset_gpio': 161,
            'max': [1440, 3200], 'rx': 18, 'tx': 40, 'fw_dt_node': 'focaltech_ts@0',
            'firmware': 'G:/ios26/device/focaltech_ts_fw_miro.bin', 'config': 'G:/ios26/device/miro_focal_thp_config.ini',
            'references': ['drivers/PaganiInput/PaganiInput.cpp (working FTS implementation)', 'UniXNU docs/drivers/community-nativefocaltechtouch.md', 'Linux drivers/input/mouse/focaltech.c (mouse-only)'],
            'note': 'K90 tree has Goodix only; a new XNU touch driver is needed (model after K90 goodix + PaganiInput)'},
  'artifacts': {'dir': 'G:/ios26/device', 'merged_dtb': 'miro-merged.dtb', 'merged_dts': 'miro-merged.dts', 'vendor_boot': 'vendor_boot_a.img', 'dtbo': 'dtbo_a.img', 'fdt_blobs': 'fdt/'},
}
d['unixnu_skeleton'] = {'profile': 'UniXNU/profiles/os/ios-26.6.2-23G90', 'device_entry': 'devices.toml: miro-ios26 (record_state=experimental)', 'ios17_untouched': True}
json.dump(d, open(p, 'w'), indent=2, ensure_ascii=False)
print('profile updated; keys:', list(d.keys()))