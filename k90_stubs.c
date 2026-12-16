/* K90/miro Phase A link stubs: temporary definitions for platform symbols
 * provided by the miro ArmCpu archive and for kernel PGO compression hooks. */

int ml_enable_monitor(void) { return 1; }
int ml_device_is_prod_fused(void) { return 1; }

int __llvm_profile_get_size_for_buffer_internal(void) { return 0; }
int __llvm_profile_write_buffer_internal(void) { return 0; }

void CleanPoC_DcacheRegion_Force_nopreempt_nohid(void) { }
