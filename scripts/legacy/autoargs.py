from pathlib import Path
p = Path('/home/g12233/miroboard-main/board.toml')
s = p.read_text()
s = s.replace('"pagani-panic-reset=0"', '"pagani-panic-reset=3"')
anchor = '  "pagani-ramoops=1",' + chr(10)
assert anchor in s, 'ramoops arg anchor'
add = ('  "pagani-ramoops=1",' + chr(10) +
       '  "pagani-ramoops-pa=2742022144",' + chr(10) +
       '  "pagani-ramoops-console=2097152",' + chr(10) +
       '  "pagani-ramoops-pmsg=2097152",' + chr(10) +
       '  "pagani-reset-after=25",' + chr(10) +
       '  "pagani-reset-seq=0x1f",' + chr(10))
s = s.replace(anchor, add, 1)
p.write_text(s)
print('board args updated for ramoops automation')