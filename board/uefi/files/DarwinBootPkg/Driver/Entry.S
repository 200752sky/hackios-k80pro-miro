// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <AsmMacroLib.h>

ASM_FUNC(DarwinCurrentEl)
  mrs x0, CurrentEL
  ret

// x0=boot_args PA, x1=entry PA, x2=owned PA, x3=owned size, x4=frame buffer
// PA (0 for none), x5=its size in bytes. EL1 only.
//
// miro 2026-10-30: the MIRO_IDMAP probe (build identity tables, turn the MMU on
// and off again) and MIRO_NOFLUSH (skip cache maintenance) are both removed.
// MIRO_IDMAP wrote its tables into the owned window -- that window is the kernel
// image, and _bootstrap_pagetables lives inside it -- with the MMU on and
// Normal-WB attributes, so those lines stayed dirty in cache. XNU then rebuilds
// the same pages with the MMU off (straight to DRAM) and, on enabling the MMU,
// reads the stale MIRO_IDMAP lines instead of its own work. That alone is enough
// to kill the first instruction fetch. The cache maintenance below is what makes
// XNU's view of the window coherent, so it must run.
ASM_FUNC(DarwinEnter)
  msr daifset, #15

  // Clean+invalidate the whole owned window [x2, x2+x3) so everything the
  // loader wrote with the MMU on (kernel segments, boot_args, device tree,
  // ramdisk) is in DRAM, not only in cache.
  add x5, x2, x3
  mrs x6, ctr_el0
  ubfx x6, x6, #16, #4          // DminLine, log2 words
  mov x7, #4
  lsl x6, x7, x6                // bytes per cache line
  sub x7, x6, #1
  bic x4, x2, x7                // line-aligned start
  dsb sy
1:
  dc civac, x4
  add x4, x4, x6
  cmp x4, x5
  b.lo 1b
  dsb sy
  ic iallu
  dsb sy
  isb

  // Hand over with translation and both caches off, as XNU's start.s expects.
  mrs x4, sctlr_el1
  bic x4, x4, #1                // M  = 0
  bic x4, x4, #4                // C  = 0
  bic x4, x4, #0x1000           // I  = 0
  msr sctlr_el1, x4
  isb
  tlbi vmalle1
  dsb sy
  isb
  br x1

// ---------------------------------------------------------------------------
// miro: the xnuloader return contract.
//
// The kernel carries a slot ("XNULDRST") that a loader patches with the
// physical address of a return stub; osfmk/arm64/loader_return.c jumps there
// when it wants the firmware to look at its log or when a checkpoint is asked
// for. A timed return (boot-arg loader_return_after) arrives with
//   x0 = TTBR0 the kernel built for the stub (1:1), x1 = log PA, x2 = log bytes,
//   x3 = reason (0 orderly, 2 checkpoint, 3 ...), x4 = intent,
// while an early checkpoint arrives at the kernel's first instruction with
//   x0 = 0, x1 = 0, x2 = 2 (reason), x3 = checkpoint number and the MMU off.
//
// The stub saves those, restores the firmware's translation regime and stack
// (captured by DarwinSaveLoaderCtx before the branch), and enters C. It never
// returns to the kernel: the firmware takes over from here.
// ---------------------------------------------------------------------------
ASM_FUNC(DarwinSaveLoaderCtx)
  mrs x0, ttbr0_el1
  mrs x1, tcr_el1
  mrs x2, sctlr_el1
  mov x3, sp
  adr x9, mLoaderCtx
  stp x0, x1, [x9]
  stp x2, x3, [x9, #16]
  ret

ASM_FUNC(DarwinReturnStub)
  msr daifset, #15
  adr x9, mLoaderRet
  stp x0, x1, [x9]
  stp x2, x3, [x9, #16]
  str x4, [x9, #32]
  adr x9, mLoaderCtx
  ldp x10, x11, [x9]
  msr ttbr0_el1, x10
  msr tcr_el1, x11
  isb
  tlbi vmalle1
  dsb sy
  isb
  ldr x10, [x9, #16]
  msr sctlr_el1, x10
  isb
  ldr x10, [x9, #24]
  mov sp, x10
  b DarwinLoaderReturn
