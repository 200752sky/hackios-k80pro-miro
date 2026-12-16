from pathlib import Path
p = Path('/home/g12233/miroboard-main/drivers/BootProgress/BootProgress.c')
s = p.read_text()
# 1) move srcstor compact block from start to end of diagnostics function
start = s.index('static void' + chr(10) + 'dump_root_diagnostics(void)')
brace = s.index('{', start) + 1
block_end = s.index('    }', brace) + len('    }')
first = s[brace:block_end]
assert 'native_source_storage_enter' in first
s = s[:brace] + s[block_end:]
# append it before the function's closing brace: find end of function
fstart = s.index('static void' + chr(10) + 'dump_root_diagnostics(void)')
# function ends at the first chr(10)+'}'+chr(10) after fstart
fend = s.index(chr(10) + '}' + chr(10), fstart)
s = s[:fend] + chr(10) + first + s[fend:]
# 2) drop the progress-text block to keep the page short
pstart = s.index('    if (&native_ufs_progress_text) {')
pend = s.index('    }' + chr(10) + '}', pstart)
# keep closing of if only
s = s[:pstart] + s[pend+len('    }' + chr(10)):]
# 3) drop the cmd line block
cstart = s.index('        if (1) {')
cend = s.index('        }' + chr(10) + '    }' + chr(10) + '}', cstart)
s = s[:cstart] + s[cend+len('        }' + chr(10)):]
p.write_text(s)
print('page trimmed and srcstor moved to end')