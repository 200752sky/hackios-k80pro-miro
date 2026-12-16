from pathlib import Path
p = Path('/home/g12233/miroboard-main/board.toml')
s = p.read_text()
s = s.replace('"pagani-ramoops-pa=2742022144"', '"pagani-ramoops-pa=0xa3500000"')
s = s.replace('"pagani-ramoops-console=2097152"', '"pagani-ramoops-console=0x200000"')
s = s.replace('"pagani-ramoops-pmsg=2097152"', '"pagani-ramoops-pmsg=0x200000"')
p.write_text(s)
print('board ramoops args now hex')