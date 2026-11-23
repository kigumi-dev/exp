/* Entry stub of the enclave. Register clearing and state sanitizing follow the Rust std
   x86_64-fortanix-unknown-sgx entry (MIT/Apache-2.0). TLS slots are those of isa/tcs.kg. */

.set TLS_TOS,          0x00
.set TLS_FLAGS,        0x08
.set TLS_LAST_RSP,     0x10
.set TLS_USER_RSP,     0x18
.set TLS_USER_RETIP,   0x20
.set TLS_USER_RBP,     0x28
.set TLS_USER_R12,     0x30
.set TLS_USER_R13,     0x38
.set TLS_USER_R14,     0x40
.set TLS_USER_R15,     0x48
.set TLS_USER_FCW,     0x50
.set TLS_USER_MXCSR,   0x54
.set TLS_TCS_ADDR,     0x58
.set TLS_HEAP_BASE,    0x60
.set TLS_HEAP_SIZE,    0x68
.set TLS_ARENA_BASE,   0x88
.set TLS_ARENA_SIZE,   0x90
.set TLS_ABORTED,      0x98

.set STATUS_FAULT,     5
.set FAULT_CRASHED,    1
.set FAULT_REENTRY,    2

.section .rodata
.balign 64
sgx_xsave_clear:
    .skip 24
    .short 0x1fbf
    .skip 486
    .quad 0, 0
    .skip 48

.macro sanitize_flags
    pushfq
    andq $~0x40400, (%rsp)
    popfq
.endm

.text
.globl sgx_entry
.type sgx_entry, @function
sgx_entry:
    mov %rcx, %gs:TLS_USER_RETIP
    mov %rsp, %gs:TLS_USER_RSP
    mov %rbp, %gs:TLS_USER_RBP
    mov %r12, %gs:TLS_USER_R12
    mov %r13, %gs:TLS_USER_R13
    mov %r14, %gs:TLS_USER_R14
    mov %r15, %gs:TLS_USER_R15
    mov %rbx, %gs:TLS_TCS_ADDR
    stmxcsr %gs:TLS_USER_MXCSR
    fnstcw %gs:TLS_USER_FCW

    mov %rdx, %r10
    mov $-1, %rax
    mov $-1, %rdx
    xrstor sgx_xsave_clear(%rip)
    lfence
    mov %r10, %rdx

    mov %gs:TLS_LAST_RSP, %r11
    test %r11, %r11
    jnz .Lresume

    mov %gs:TLS_TOS, %rsp
    lea __enclave_base(%rip), %rax
    add %rax, %rsp
    btsq $0, %gs:TLS_FLAGS
    jc .Lnot_parked

    mov %r8, %gs:TLS_ARENA_BASE
    mov %r9, %gs:TLS_ARENA_SIZE
    sanitize_flags

    lea __rela_dyn_start(%rip), %rsi
    lea __rela_dyn_end(%rip), %rdi
    lea __enclave_base(%rip), %rdx
1:
    cmp %rdi, %rsi
    jae 2f
    mov (%rsi), %r8
    mov 16(%rsi), %r9
    add %rdx, %r9
    mov %r9, (%rdx, %r8)
    add $24, %rsi
    jmp 1b
2:
    mov %gs:TLS_HEAP_BASE, %rdi
    add %rdx, %rdi
    mov %gs:TLS_HEAP_SIZE, %rsi
    and $-16, %rsp
    call sgx_libc_heap_init
    xor %edi, %edi
    xor %esi, %esi
    call kigumi_main
    movq $1, %gs:TLS_ABORTED
    mov $STATUS_FAULT, %edi
    mov $FAULT_CRASHED, %esi
    xor %edx, %edx
    xor %r8, %r8
    xor %r9, %r9
    jmp .Lexit

.Lnot_parked:
    mov $STATUS_FAULT, %edi
    mov $FAULT_REENTRY, %esi
    xor %edx, %edx
    xor %r8, %r8
    xor %r9, %r9
    jmp .Lexit

.Lresume:
    cmpq $0, %gs:TLS_ABORTED
    jne .Laborted
    movq $0, %gs:TLS_LAST_RSP
    mov %r11, %rsp
    ldmxcsr (%rsp)
    fldcw 4(%rsp)
    add $8, %rsp
    sanitize_flags
    pop %r11
    mov %rdi, 0(%r11)
    mov %rsi, 8(%r11)
    mov %rdx, 16(%r11)
    mov %r8, 24(%r11)
    mov %r9, 32(%r11)
    pop %rbx
    pop %rbp
    pop %r12
    pop %r13
    pop %r14
    pop %r15
    pop %r11
    lfence
    jmp *%r11

/* The enclave aborted earlier; keep TLS_LAST_RSP so every later entry lands here too. */
.Laborted:
    mov %gs:TLS_TOS, %rsp
    lea __enclave_base(%rip), %rax
    add %rax, %rsp
    mov $STATUS_FAULT, %edi
    mov $FAULT_CRASHED, %esi
    xor %edx, %edx
    xor %r8, %r8
    xor %r9, %r9
    jmp .Lexit

/* void sgx_yield(uint64_t regs[5]): leaves with rdi, rsi, rdx, r8, r9 loaded from regs and,
   on the next EENTER, stores the incoming registers there and returns. */
.globl sgx_yield
.type sgx_yield, @function
sgx_yield:
    push %r15
    push %r14
    push %r13
    push %r12
    push %rbp
    push %rbx
    push %rdi
    sub $8, %rsp
    fnstcw 4(%rsp)
    stmxcsr (%rsp)
    mov %rsp, %gs:TLS_LAST_RSP
    mov 8(%rdi), %rsi
    mov 16(%rdi), %rdx
    mov 24(%rdi), %r8
    mov 32(%rdi), %r9
    mov 0(%rdi), %rdi

.Lexit:
    xor %r10, %r10
    xor %r11, %r11
    mov %rdx, %rcx
    mov $-1, %rax
    mov %rax, %rdx
    xrstor sgx_xsave_clear(%rip)
    mov %rcx, %rdx
    pushq $0
    popfq
    mov %gs:TLS_USER_R12, %r12
    mov %gs:TLS_USER_R13, %r13
    mov %gs:TLS_USER_R14, %r14
    mov %gs:TLS_USER_R15, %r15
    mov %gs:TLS_USER_RETIP, %rbx
    mov %gs:TLS_USER_RSP, %rsp
    mov %gs:TLS_USER_RBP, %rbp
    fldcw %gs:TLS_USER_FCW
    ldmxcsr %gs:TLS_USER_MXCSR
    mov $4, %eax
    enclu

.section .note.GNU-stack, "", @progbits
