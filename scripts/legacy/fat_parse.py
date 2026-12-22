#!/usr/bin/env python3
import struct
blob = open('/mnt/g/ios26/stub/boot26_blob.bin','rb').read()
base = 0x3000b0
bs = blob[base:base+512]
jmp, oem = bs[0:3].hex(), bs[3:11]
bps, spc, rsvd, nfats, rootent, tot16, media, fatsz16 = struct.unpack_from('<HBHBHHBH', bs, 11)
tot32 = struct.unpack_from('<I', bs, 32)[0]
print(f'jmp={jmp} oem={oem} bytes/sec={bps} sec/clus={spc} reserved={rsvd} fats={nfats} rootent={rootent} tot16={tot16} media=0x{media:x} fatsz16={fatsz16} tot32={tot32}')
if bps in (512,1024,2048,4096) and spc:
    if rootent == 0 and fatsz16 == 0:
        fatsz = struct.unpack_from('<I', bs, 36)[0]
        rootclus = struct.unpack_from('<I', bs, 44)[0]
        fstype = bs[82:90]
        print('FAT32 fatsz', fatsz, 'rootclus', rootclus, 'fstype', fstype, 'totsec', tot32)
        # read FAT + root dir
        fat_off = base + rsvd*bps
        fat_bytes = fatsz*bps
        fat = blob[fat_off:fat_off+fat_bytes]
        data_off = fat_off + nfats*fat_bytes
        def clus_data(c):
            return data_off + (c-2)*spc*bps
        # root directory entries
        rc = clus_data(rootclus) if rootclus >= 2 else 0
        entries = []
        def listdir(c, depth=0):
            if depth > 2: return
            d = clus_data(c)
            for i in range(spc*bps//32):
                e = blob[d+i*32:d+i*32+32]
                if len(e) < 32: break
                if e[0] == 0: break
                if e[0] == 0xE5: continue
                attr = e[11]
                name = e[:8].decode('latin1').strip() + (('.' + e[8:11].decode('latin1').strip()) if e[8:11].strip() else '')
                if attr & 0x08:
                    entries.append(('/' + name, 'volume'))
                elif attr & 0x10:
                    clus = struct.unpack_from('<H', e, 26)[0] | (struct.unpack_from('<H', e, 20)[0] << 16)
                    entries.append((name, f'dir clus={clus}'))
                    listdir(clus, depth+1)
                else:
                    clus = struct.unpack_from('<H', e, 26)[0] | (struct.unpack_from('<H', e, 20)[0] << 16)
                    size = struct.unpack_from('<I', e, 28)[0]
                    entries.append((name, f'file {size} clus={clus}'))
        listdir(rootclus)
        for n, d in entries: print(' ', n, d)
        print('entries', len(entries))
else:
    print('not FAT')