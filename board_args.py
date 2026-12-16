from pathlib import Path
p = Path('/home/g12233/miroboard-main/board.toml')
s = p.read_text()
s = s.replace('"pagani-panic-reset=20"', '"pagani-panic-reset=0"')
s = s.replace('"pagani-wdog=30"', '"pagani-wdog=0"')
p.write_text(s)
print('board args updated: panic-reset=0 wdog=0')