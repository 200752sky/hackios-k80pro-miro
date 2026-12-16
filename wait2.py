from pathlib import Path
q = Path('/home/g12233/miroboard-main/package/SourceStorage.cpp')
t = q.read_text()
old = ('    for (unsigned spins = 0; spins < 600 && boot_progress_root_count() == 0; spins++) {' + chr(10) +
       '        IODelay(1000);' + chr(10) +
       '    }')
assert old in t, 'wait loop anchor'
new = ('    for (unsigned spins = 0; spins < 900 && boot_progress_root_count() == 0; spins++) {' + chr(10) +
       '        IOSleep(50);' + chr(10) +
       '    }')
t = t.replace(old, new, 1)
q.write_text(t)
print('wait loop uses IOSleep')