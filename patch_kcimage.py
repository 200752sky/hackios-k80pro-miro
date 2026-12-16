#!/usr/bin/env python3
p='/home/g12233/UniXNU-main/kits/XnuPrelink/kc_image.py'
s=open(p).read()
s=s.replace('''        if imports:
            raise ValueError('Chained fixup imports are not supported')''',
'''        # Chained binds (imports) name a symbol of the output collection, not a VA;
        # leave those sites out of the map and let the emitter/stub pass decide them.
        _ = imports''')
s=s.replace('''                        if (value >> 62) & 1:
                            raise ValueError('Chained binds are not supported')''',
'''                        if (value >> 62) & 1:
                            step = (value >> 51) & 0x7ff
                            if not step:
                                break
                            site += step * 4
                            continue''')
open(p,'w').write(s)
print('kc_image fixups patched; imports raise removed:', 'Chained fixup imports are not supported' not in s)