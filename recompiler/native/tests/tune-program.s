// A program of our own in the shapes compilers make, for test_tune.py: what
// tune.cpp speeds up, and what it must leave alone. A blank line and a label
// begin a function; every label without a digit is one.

// --- Leaves: no loop, no call, nothing that can wait or trap.
sum:
  add x0, x0, x1
  ret

largest:
  cmp x0, x1
  csel x9, x0, x1, gt
  cmp x9, x2
  csel x0, x9, x2, gt
  ret

blend:
  fsub s16, s1, s0
  fmadd s0, s16, s2, s0
  fmov s17, #1.0
  fcmp s0, s17
  fcsel s0, s0, s17, mi
  ret

touch:
  ldr x9, [x0, #16]
  add x10, x9, #1
  str x10, [x0, #16]
  stp xzr, x1, [x0, #24]
  ldr q16, [x0, #48]
  fadd v16.4s, v16.4s, v0.4s
  str q16, [x0, #64]
  ret

// --- Loops, which have to stop for the collector.
total:
  mov x8, xzr
  and x1, x1, #15
  cbz x1, 2f
1:
  ldr x9, [x0], #8
  add x8, x8, x9
  subs x1, x1, #1
  b.ne 1b
2:
  mov x0, x8
  ret

transform:
  ldp q16, q17, [x1]
  ldp q18, q19, [x1, #32]
  mov w8, #6
1:
  ldr q0, [x0]
  fmul v20.4s, v16.4s, v0.s[0]
  fmla v20.4s, v17.4s, v0.s[1]
  fmla v20.4s, v18.4s, v0.s[2]
  fadd v20.4s, v20.4s, v19.4s
  str q20, [x0], #16
  subs w8, w8, #1
  b.ne 1b
  ret

search:
  mov w8, wzr
  mov w9, #30
1:
  add w10, w8, w9
  lsr w10, w10, #1
  ldr x11, [x0, w10, uxtw #3]
  cmp x11, x1
  b.eq 3f
  b.hi 2f
  add w8, w10, #1
  cmp w8, w9
  b.lt 1b
  b 4f
2:
  mov w9, w10
  cmp w8, w9
  b.lt 1b
4:
  mov w0, #-1
  ret
3:
  mov w0, w10
  ret

increment:
1:
  ldaxr x8, [x0]
  add x9, x8, x1
  stlxr w10, x9, [x0]
  cbnz w10, 1b
  mov x0, x9
  dmb ish
  ret

// --- Calls, with everything a frame holds.
average:
  stp x29, x30, [sp, #-32]!
  mov x29, sp
  stp x19, x20, [sp, #16]
  mov x19, x0
  mov x20, x1
  bl total
  mov x9, x0
  mov x0, x19
  mov x1, x9
  bl touch
  mov x0, x20
  mov x1, #3
  bl sum
  asr x0, x0, #2
  ldp x19, x20, [sp, #16]
  ldp x29, x30, [sp], #32
  ret

weigh:
  stp d9, d8, [sp, #-48]!
  stp x29, x30, [sp, #16]
  stp x20, x19, [sp, #32]
  movi d8, #0
  mov x19, x0
  mov w20, #5
1:
  ldp s0, s1, [x19], #8
  fmov s2, #0.25
  bl blend
  fadd s8, s8, s0
  subs w20, w20, #1
  b.ne 1b
  fmov s0, s8
  ldp x20, x19, [sp, #32]
  ldp x29, x30, [sp, #16]
  ldp d9, d8, [sp], #48
  ret

countdown:
  and x0, x0, #7
  cbz x0, 1f
  stp x29, x30, [sp, #-16]!
  mov x29, sp
  sub x0, x0, #1
  bl countdown
  add x0, x0, #2
  ldp x29, x30, [sp], #16
1:
  ret

make_pair:
  stp x0, x1, [x8]
  str d0, [x8, #16]
  ret

use_pair:
  sub sp, sp, #48
  str x30, [sp, #32]
  mov x8, sp
  bl make_pair
  ldp x9, x10, [sp]
  ldr d1, [sp, #16]
  add x0, x9, x10
  fadd d0, d1, d1
  ldr x30, [sp, #32]
  add sp, sp, #48
  ret

// --- Calls and jumps through a register.
virtual:
  str x30, [sp, #-16]!
  ldr x9, [x0]
  ldr x9, [x9, #24]
  mov x1, #7
  blr x9
  add x0, x0, #1
  ldr x30, [sp], #16
  ret

forward:
  ldr x2, [x0, #8]
  mov x1, xzr
  br x2

choose:
  and x8, x0, #3
  adr x9, 1f
  add x10, x9, x8, lsl #3
  mov w0, #9
  br x10
1:
  mov w0, #1
  ret
  mov w0, #2
  ret
  mov w0, #3
  ret
  nop
  ret

// --- Functions that bend the calling convention, as outlined code does.
// Reads x9 and leaves x10 and the flags to its caller.
outlined:
  adds x10, x9, #1
  ret

use_outlined:
  str x30, [sp, #-16]!
  mov x9, x1
  bl outlined
  csel x0, x10, x0, ne
  cinc x0, x0, mi
  ldr x30, [sp], #16
  ret

// Ends in it: the same goes for whoever calls this.
outlined_twice:
  add x9, x9, x2
  b outlined

use_outlined_twice:
  str x30, [sp, #-16]!
  sub x9, x0, x1
  bl outlined_twice
  cset w8, vs
  cinc x0, x10, cs
  add x0, x0, x8
  ldr x30, [sp], #16
  ret

// A vector register handed over the same way.
splat:
  dup v16.4s, w0
  ret

use_splat:
  str x30, [sp, #-16]!
  mov x3, x1
  bl splat
  str q16, [x3]
  ldr x30, [sp], #16
  ret

// The first function runs on into the second, which others enter by itself.
early:
  mov x11, #5
  lsl x12, x1, #2

late:
  add x0, x0, x11
  eor x0, x0, x12
  ret

use_late:
  str x30, [sp, #-16]!
  mov x11, #6
  mov x12, x2
  bl late
  ldr x30, [sp], #16
  ret

// Saves whatever could hold an argument.
variadic:
  sub sp, sp, #224
  stp x29, x30, [sp, #208]
  stp q0, q1, [sp]
  stp q2, q3, [sp, #32]
  stp q4, q5, [sp, #64]
  stp q6, q7, [sp, #96]
  stp x1, x2, [sp, #136]
  stp x3, x4, [sp, #152]
  stp x5, x6, [sp, #168]
  str x7, [sp, #184]
  and x8, x0, #7
  add x9, sp, #128
  ldr x0, [x9, x8, lsl #3]
  ldr q0, [sp, x8, lsl #4]
  ldp x29, x30, [sp, #208]
  add sp, sp, #224
  ret

// --- What the runtime does itself, and what never comes back.
thread:
  mrs x8, tpidr_el0
  ldr x9, [x8, #40]
  eor x0, x0, x9
  ret

checked:
  cbnz x0, 1f
  brk #1
1:
  ldr x0, [x0, #8]
  ret

throw:
  str x0, [sp, #-16]!
  adds x9, x0, #1
  brk #2

// The code after the call to throw belongs to nobody.
throwing:
  str x30, [sp, #-16]!
  tbnz w0, #1, 1f
  bl touch
  ldr x30, [sp], #16
  ret
1:
  bl throw
  add x0, x9, x10
  csel x0, x0, x13, lo
  str q17, [x0]
  brk #3

// Stores every register, right or not.
dump:
  stp x9, x10, [x0]
  stp x11, x12, [x0, #16]
  stp x13, x14, [x0, #32]
  stp q16, q17, [x0, #48]
  mrs x9, nzcv
  str x9, [x0, #96]
  ret

use_dump:
  str x30, [sp, #-16]!
  add x9, x0, x1
  bl dump
  ldr x30, [sp], #16
  ret
