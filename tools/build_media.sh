#!/bin/bash
# Run on macOS with the prepared kernel and userland checkout paths.
set -euo pipefail
U=$(cd "$1/userland/src" && pwd)
D=$(cd "$2/tools/userland-driver" && pwd)
mkdir "$3"
cd "$3"
common=(-arch arm64e -miphoneos-version-min=26.0)
inc=(-I"$U/boot" -I"$U/inject" -I"$U/gfx" -I"$U/services" -I"$U/apps" -I"$U/tests" -I"$D")
cc=(xcrun -sdk iphoneos clang "${common[@]}")
for src in inject/inject_media services/camera_device services/camera_isp; do
    "${cc[@]}" -O2 "${inc[@]}" -c "$U/$src.c" -o "${src##*/}.o"
done
"${cc[@]}" -dynamiclib -install_name /annibale/lib/libannibale-media.dylib \
    -framework CoreFoundation -framework CoreMedia -framework CoreVideo -framework IOSurface \
    -lobjc -lMobileGestalt inject_media.o camera_device.o camera_isp.o -o libannibale-media.dylib
metal=(-O1 -fno-objc-arc -framework Foundation -framework IOKit -framework Metal -lobjc
       -Wno-unused-command-line-argument "${inc[@]}")
"${cc[@]}" "${metal[@]}" -dynamiclib -install_name /annibale/lib/libannibalemetal.dylib \
    "$D/annibalemetal.m" "$D/annibaledrawable.m" -o libannibalemetal.dylib
"${cc[@]}" "${metal[@]}" -bundle "$D/annibalemetal.m" "$D/annibaledrawable.m" -o AnnibaleMetal
for item in libannibale-media.dylib libannibalemetal.dylib AnnibaleMetal; do
    codesign --force --sign - "$item"
    codesign --verify "$item"
    shasum -a 256 "$item"
done
