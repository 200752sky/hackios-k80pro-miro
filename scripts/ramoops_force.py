from pathlib import Path
p = Path('/home/g12233/miroboard-main/drivers/BootProgress/RamoopsLog.c')
s = p.read_text()
a = '    (void)ramoops_platform_arg("pagani-ramoops-pa", &pa, sizeof(pa));'
assert a in s, 'pa arg anchor'
s = s.replace(a, '    int pa_given = ramoops_platform_arg("pagani-ramoops-pa", &pa, sizeof(pa));', 1)
b = '    if (pa < ram + ram_bytes && ram < pa + total) return refuse("region overlaps XNU RAM", ram, ram + ram_bytes);'
assert b in s, 'overlap check anchor'
s = s.replace(b, '    if (!pa_given && pa < ram + ram_bytes && ram < pa + total) return refuse("region overlaps XNU RAM", ram, ram + ram_bytes);', 1)
p.write_text(s)
print('ramoops overlap check relaxed for explicit PA')