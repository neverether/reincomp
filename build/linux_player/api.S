// The Unity 2019 IL2CPP C entry points take up to six integer/pointer arguments.
// Preserve SysV register contents at the boundary without reading absent C arguments.
.text
#define API(name, pc) .globl name ; .type name,@function ; name: ; mov $pc,%eax ; jmp .Linvoke ; .size name,.-name
// GameAssembly exports its own il2cpp_gc_wbarrier_set_field (write_barrier.h);
// the translated one stays reachable for threads the collector does not know yet.
#define il2cpp_gc_wbarrier_set_field il2cpp_gc_wbarrier_set_field_translated
#include "api.inc"
// Unwind information: il2cpp_raise_exception leaves through this frame with a
// C++ exception (see linux_il2cpp_invoke).
.Linvoke:
    .cfi_startproc
    push %r9
    .cfi_adjust_cfa_offset 8
    push %r8
    .cfi_adjust_cfa_offset 8
    push %rcx
    .cfi_adjust_cfa_offset 8
    push %rdx
    .cfi_adjust_cfa_offset 8
    push %rsi
    .cfi_adjust_cfa_offset 8
    push %rdi
    .cfi_adjust_cfa_offset 8
    mov %rsp,%rsi
    mov %eax,%edi
    sub $8,%rsp
    .cfi_adjust_cfa_offset 8
    call linux_il2cpp_invoke
    add $56,%rsp
    .cfi_adjust_cfa_offset -56
    ret
    .cfi_endproc
.section .note.GNU-stack,"",@progbits
