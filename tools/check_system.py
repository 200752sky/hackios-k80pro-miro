#!/usr/bin/env python3
"""Read-only layout and version check for a staged miro System volume."""
import plistlib
from pathlib import Path
import stat
import sys


def inspect(image, tools):
    sys.path.insert(0, str(tools))
    import apfs

    container = apfs.Container(str(image))
    try:
        volumes = container.volumes()
        if len(volumes) != 1 or volumes[0].volname != "System":
            raise ValueError("expected one System volume")
        volume = volumes[0]
        cache = {}

        def inode(path):
            oid = 2
            for component in path.split("/"):
                if oid not in cache:
                    cache[oid] = {name: child for name, child, _ in volume.dir_entries(oid)}
                oid = cache[oid].get(component)
                if oid is None:
                    raise ValueError("missing /" + path)
            return volume.inode(oid)

        version = plistlib.loads(inode("System/Library/CoreServices/SystemVersion.plist").contents())
        actual = tuple(version.get(k) for k in ("ProductName", "ProductVersion", "ProductBuildVersion"))
        print("System:", *actual, "files:", volume.num_files)
        if actual != ("iPhone OS", "26.6.2", "23G90"):
            raise ValueError("expected iPhone OS 26.6.2 (23G90)")
        if not stat.S_ISDIR(inode("annibale").mode):
            raise ValueError("invalid /annibale mount point")
        for path in ("sbin/launchd", "sbin/launchd.ios"):
            item = inode(path)
            if not stat.S_ISREG(item.mode) or not item.mode & 0o111 or not item.size:
                raise ValueError("invalid executable /" + path)
            print(path, item.size)
        path = "System/Cryptexes/OS/System/Library/Caches/com.apple.dyld/dyld_shared_cache_arm64e"
        item = inode(path)
        if not stat.S_ISREG(item.mode) or not item.size:
            raise ValueError("invalid dyld cache")
        print(path, item.size)
    finally:
        container.close()


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit("usage: check_system.py APFS_TOOLS IMAGE")
    try:
        inspect(Path(sys.argv[2]), Path(sys.argv[1]).resolve())
    except (ValueError, OSError, plistlib.InvalidFileException) as error:
        sys.exit(str(error))
