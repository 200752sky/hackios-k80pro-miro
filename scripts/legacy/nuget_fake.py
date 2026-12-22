#!/usr/bin/env python3
import zipfile, os, stat
base = '/home/g12233/nuget-cache'
pkg = base + '/mu_nasm.20016.1.1.nupkg'
out = base + '/pkg/mu_nasm'
os.makedirs(out, exist_ok=True)
z = zipfile.ZipFile(pkg)
z.extractall(out)
print('extracted', len(z.namelist()), 'entries')
# make binaries executable
for root, dirs, files in os.walk(out):
    for f in files:
        p = os.path.join(root, f)
        if f in ('nasm', 'nasm.exe') or f.endswith(('.so',)) or os.access(p, os.X_OK):
            try: os.chmod(p, os.stat(p).st_mode | stat.S_IEXEC)
            except Exception: pass
for line in sorted(os.listdir(out))[:12]:
    print(' ', line)
# wrapper
w = '/home/g12233/bin/nuget-fake'
open(w, 'w', encoding='utf-8').write('''#!/bin/bash
# Minimal nuget replacement for the Mu build: only the two commands edk2toolext uses.
set -u
if [ "${1:-}" = "locals" ] && [ "${2:-}" = "global-packages" ]; then
  echo "global-packages: /home/g12233/nuget-cache/global-packages"
  exit 0
fi
if [ "${1:-}" = "install" ]; then
  out=""
  args=("$@")
  for ((i=0;i<${#args[@]};i++)); do
    if [ "${args[i]}" = "-OutputDirectory" ]; then out="${args[i+1]}"; fi
  done
  if [ -z "$out" ]; then echo 'no output dir' >&2; exit 1; fi
  mkdir -p "$out"
  rm -rf "$out/mu_nasm"
  cp -r /home/g12233/nuget-cache/pkg/mu_nasm "$out/mu_nasm"
  exit 0
fi
echo "unsupported nuget command: $*" >&2
exit 1
''')
os.chmod(w, 0o755)
print('wrapper written:', w)