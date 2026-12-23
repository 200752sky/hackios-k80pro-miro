#!/usr/bin/env python3
"""Merge the Bluetooth LaunchDaemon jobs into the staged root's launchd cache.

usage: add_bt_jobs.py ROOT/xpc/launchd.plist JOBS.plist [JOBS.plist ...]

build.sh's mkcache.py builds the iOS 26 launchd cache from the few jobs in
root/LaunchDaemons (which exclude Bluetooth). The K80 port adds the stock
Bluetooth daemons plus the BlueTool replacement and the bluetoothd transport
environment (BT_CHIP=ACI BT, BT_HCI_TRANSPORT=H4:POSIX) stored in
bluetooth_jobs.plist, keyed by /System/Library/LaunchDaemons/<name>.plist, and
further daemon jobs (chronod, mobiletimerd, coreduetd, WirelessRadioManager)
from extra_jobs.plist.
"""
import plistlib
import sys

if len(sys.argv) < 3:
    sys.exit(__doc__)
cache_path = sys.argv[1]
jobs_paths = sys.argv[2:]
with open(cache_path, "rb") as f:
    cache = plistlib.load(f)
daemons = cache.setdefault("LaunchDaemons", {})
for jobs_path in jobs_paths:
    with open(jobs_path, "rb") as f:
        jobs = plistlib.load(f)
    overlap = sorted(set(daemons) & set(jobs))
    daemons.update(jobs)
    print(f"add_bt_jobs.py: {jobs_path}: merged {len(jobs)} jobs ({len(overlap)} replaced)")
with open(cache_path, "wb") as f:
    plistlib.dump(cache, f, fmt=plistlib.FMT_BINARY, sort_keys=True)
print(f"add_bt_jobs.py: {len(daemons)} jobs total")
