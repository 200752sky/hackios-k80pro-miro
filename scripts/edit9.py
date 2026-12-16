from pathlib import Path
ai=Path('osfmk/arm/arm_init.c')
a=ai.read_text()
anchor='extern uint64_t __static_ifinit_slots[] __asm("section$start$__BOOTDATA$__static_ifinit");'
assert anchor in a, 'anchor'
a=a.replace(anchor, 'extern volatile unsigned long long miro_mmu_magic, miro_mmu_word0;'+chr(10)+anchor,1)
tail='R5=%llx,%llx",'
assert tail in a, 'fmt tail'
a=a.replace(tail, 'R5=%llx,%llx MU=%llx,%llx",',1)
argtail='miro_ring_addr[5], miro_ring_raw[5]);'
assert argtail in a, 'args tail'
a=a.replace(argtail, 'miro_ring_addr[5], miro_ring_raw[5],'+chr(10)+'    miro_mmu_magic, miro_mmu_word0);',1)
ai.write_text(a)
print('edited')