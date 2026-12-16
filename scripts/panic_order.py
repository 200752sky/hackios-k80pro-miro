from pathlib import Path
p = Path('/home/g12233/miroboard-main/drivers/BootProgress/BootProgress.c')
s = p.read_text()
msg_start = s.index('text_raw("MESSAGE N321')
frames_start = s.index('text_raw("BACKTRACE (x29 chain, return addresses)')
last_stage = s.index('text_raw("last stage: ")')
block_msg = s[msg_start:frames_start]
block_frames = s[frames_start:last_stage]
assert 'BACKTRACE' in block_frames and 'MESSAGE' in block_msg
s = s[:msg_start] + block_frames + block_msg + s[last_stage:]
p.write_text(s)
print('panic printer reordered: frames first')