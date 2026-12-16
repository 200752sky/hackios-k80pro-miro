#!/usr/bin/env python3
"""Build a 120 Hz-only view of the miro panel node so dts2panelxml.py picks the right timing."""
import re

SRC = '/mnt/g/ios26/device/miro-merged.dts'
OUT = '/mnt/g/ios26/device/miro-panel-120hz.dts'
NODE = 'qcom,mdss_dsi_o11u_42_02_0b_dsc_cmd'

lines = open(SRC, encoding='utf-8', errors='replace').read().splitlines()
# find the real node (not the alias line)
start = None
for i, l in enumerate(lines):
    s = l.strip()
    if s.startswith(NODE) and s.endswith('{') and '=' not in s and 'aliases' not in s:
        start = i; break
assert start is not None, 'panel node not found'
depth = 0
end = start
for i in range(start, len(lines)):
    depth += lines[i].count('{') - lines[i].count('}')
    if depth == 0 and i > start:
        end = i; break
block = lines[start:end+1]

# top-level properties inside the node (no nesting) and the timing blocks
top_props = []
timings = {}
depth = 0
cur_timing = None
timing_buf = []
for l in block[1:-1]:
    opens, closes = l.count('{'), l.count('}')
    stripped = l.strip()
    if depth == 0 and opens == 0 and '=' in stripped and stripped.endswith(';'):
        top_props.append('\t\t' + stripped)
    if depth == 0 and stripped.startswith('timing@') and opens == 1:
        cur_timing = stripped.split('{')[0].strip()
        timing_buf = []
        depth = 1
        continue
    if cur_timing:
        depth += opens - closes
        if depth == 0:
            timings[cur_timing] = timing_buf
            cur_timing = None
            timing_buf = []
            continue
        if stripped.endswith(';') and opens == 0:
            timing_buf.append('\t\t\t' + stripped)

print('timings:', sorted(timings), 'top props:', len(top_props))
# 120 Hz: framerate 0x78
want = None
for name, body in timings.items():
    if any('panel-framerate = <0x78>' in x for x in body):
        want = name; break
assert want, 'no 120 Hz timing found'
print('using', want)

out = ['/dts-v1/;', '/ {']
out.append('\tpanel_lbl: %s {' % NODE)
out.extend(top_props)
out.append('\t\tqcom,mdss-dsi-display-timings {')
out.append('\t\t\t%s {' % want)
out.extend(timings[want])
out.append('\t\t\t};')
out.append('\t\t};')
out.append('\t};')
out.append('};')
open(OUT, 'w', encoding='utf-8').write('\n'.join(out) + '\n')
print('wrote', OUT, len(out), 'lines')