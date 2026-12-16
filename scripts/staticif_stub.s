.text
.global stub
stub:
  stp x29, x30, [sp, #-32]!
  stp x19, x20, [sp, #16]
  mov x19, x0
  movz x8, #0xefb8
  movk x8, #0x0a78, lsl #16
  movk x8, #0xfff0, lsl #32
  movk x8, #0xffff, lsl #48
  mov x0, x19
  blr x8
  movz x8, #0xe15c
  movk x8, #0x0a83, lsl #16
  movk x8, #0xfff0, lsl #32
  movk x8, #0xffff, lsl #48
  mov x0, x19
  blr x8
  ldp x19, x20, [sp, #16]
  ldp x29, x30, [sp], #32
  ret
