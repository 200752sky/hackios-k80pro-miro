from pathlib import Path
p = Path('/home/g12233/miroboard-main/drivers/BootProgress/BootProgress.c')
s = p.read_text()
start = s.index('static void\ndump_kernel_log(void)')
end = s.index('\n}\n', start) + 3
block = s[start:end]
block = block.replace('putc(', 'putc_raw(')
s = s[:start] + block + s[end:]
p.write_text(s)
print(block[:200])