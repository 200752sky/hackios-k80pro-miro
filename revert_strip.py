from pathlib import Path
p = Path('/home/g12233/UniXNU-main/kits/XnuPrelink/fileset_emit.py')
s = p.read_text()
block = ("        # miro: AppleImage4 has no IMG4 environment; never publish its personalities." + chr(10) +
        "        if entry['CFBundleIdentifier'] == 'com.apple.security.AppleImage4':" + chr(10) +
        "            entry.pop('IOKitPersonalities', None)" + chr(10))
assert block in s, 'strip block missing'
s = s.replace(block, '', 1)
p.write_text(s)
print('prelink personalities strip reverted')