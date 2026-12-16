from pathlib import Path
p = Path('/home/g12233/UniXNU-main/out/miro/ipados-26.5.2-23F84/miro_defconfig26/tree/.cache/xnu-work/osfmk/prng/prng_random.c')
s = p.read_text()
anchor = 'kern_return_t\nsource_corecrypto14_start_once(kmod_info_t *module, void *data)\n{'
if anchor not in s:
    anchor = 'source_corecrypto14_start_once(kmod_info_t *module, void *data)' + chr(10) + '{'
assert anchor in s, 'start_once anchor missing'
ins = (anchor + chr(10) +
       '	/* miro: the source-built provider is already active; do not start the original kext. */' + chr(10) +
       '	if (source_corecrypto14_source_active) {' + chr(10) +
       '		return source_corecrypto14_status;' + chr(10) +
       '	}')
s = s.replace(anchor, ins, 1)
# declare the flag before the function (after original_state declaration)
decl_anchor = 'static unsigned source_corecrypto14_original_state;'
assert decl_anchor in s, 'state decl missing'
s = s.replace(decl_anchor, decl_anchor + chr(10) + 'bool source_corecrypto14_source_active;', 1)
# set it in the source path of bootstrap
set_anchor = '	info.address = (vm_address_t)&_mh_execute_header;'
assert set_anchor in s, 'bootstrap source path missing'
s = s.replace(set_anchor, '	source_corecrypto14_source_active = true;' + chr(10) + set_anchor, 1)
p.write_text(s)
print('source corecrypto start_once short-circuit added')