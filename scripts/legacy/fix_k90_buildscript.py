from pathlib import Path
p = Path('/home/g12233/k90tree/scripts/build-xnu-4k-baseline.sh')
s = p.read_text()
old = 'for PATCH in "$ROOT"/patches/xnu/*.patch "$ROOT"/kits/XnuPrelink/patches/*.patch; do'
new = ('shopt -s nullglob' + chr(10) +
       'K90_PATCHES=("$ROOT"/patches/xnu/*.patch "$ROOT"/kits/XnuPrelink/patches/*.patch)' + chr(10) +
       'shopt -u nullglob' + chr(10) +
       'for PATCH in "${K90_PATCHES[@]+\"${K90_PATCHES[@]}\"}"; do')
assert old in s, 'patch loop anchor'
s = s.replace(old, new, 1)
p.write_text(s)
print('scratch build script patched for empty patch dirs')