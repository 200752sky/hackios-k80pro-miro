from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/osfmk/arm64/machine_routines.c')
s = p.read_text()
old = 'assert(_unsafe_kernel_text_initialized);' + chr(10) + '	return _unsafe_kernel_text;'
new = ('/* miro: our ADT carries no kernel-ctrr-to-be-enabled, so the iBoot hand-off' + chr(10) +
       '	 * never marks this tunable initialized; report the safe value instead of asserting. */' + chr(10) +
       '	if (!_unsafe_kernel_text_initialized) {' + chr(10) +
       '		return false;' + chr(10) +
       '	}' + chr(10) +
       '	return _unsafe_kernel_text;')
assert old in s, 'assert anchor missing'
s = s.replace(old, new, 1)
p.write_text(s)
print('ml_unsafe_kernel_text assertion relaxed')