from pathlib import Path
p = Path('/home/g12233/miroboard-main/drivers/BootProgress/BootProgress.c')
s = p.read_text()
# A) call log-tail dump in panic printer after caller/MPIDR
a = 'value_raw("caller", caller); value_raw("MPIDR", mpidr);' + chr(10)
assert a in s, 'caller anchor missing'
s = s.replace(a, a + '    panic_dump_log_tail(7);' + chr(10), 1)
# B) stall detector at poll entry
b = ('    (void)unused0; (void)unused1;' + chr(10) +
     '    if (panic_state) return;' + chr(10))
assert b in s, 'poll entry anchor missing'
det = ('    {' + chr(10) +
       '        static unsigned last_stage_seen, stall_ticks;' + chr(10) +
       '        if (stage_count != last_stage_seen) { last_stage_seen = stage_count; stall_ticks = 0; }' + chr(10) +
       '        else if (poll_count > 90) {' + chr(10) +
       '            if (++stall_ticks == 45) {' + chr(10) +
       '                extern void panic(const char *, ...) __attribute__((noreturn));' + chr(10) +
       '                panic("miro: boot stalled at %s", stage_count ? stages[(stage_count - 1) % HISTORY] : "no stage");' + chr(10) +
       '            }' + chr(10) +
       '        }' + chr(10) +
       '    }' + chr(10))
s = s.replace(b, b + det, 1)
p.write_text(s)
print('stall detector and log dump wired')