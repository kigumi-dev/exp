/* Enters an enclave with ENCLU[EENTER] directly, for hosts whose kernel was booted with
   `vdso=0` (SGX-Step setups do this), where __vdso_sgx_enter_enclave cannot be looked up.
   The vDSO path stays preferred: it reports enclave exceptions instead of delivering the
   fault to the host process.

   int kg_sgx_eenter(uint64_t tcs, struct kg_sgx_regs *io);
   rdi = tcs, rsi = io. Returns 0. */

.text
.globl kg_sgx_eenter
.type kg_sgx_eenter, @function
kg_sgx_eenter:
    push %rbx
    push %rbp
    push %r12
    push %r13
    push %r14
    push %r15
    push %rsi                       /* keep io across the enclave call */

    mov %rdi, %rbx                  /* TCS */
    mov 0(%rsi), %rdi
    mov 16(%rsi), %rdx
    mov 24(%rsi), %r8
    mov 32(%rsi), %r9
    mov 8(%rsi), %rsi               /* load rsi last: it held io */
    mov $2, %eax                    /* EENTER */
    lea .Laep(%rip), %rcx           /* AEP, and the enclave's return address */
    enclu

    pop %rax                        /* io */
    mov %rdi, 0(%rax)
    mov %rsi, 8(%rax)
    mov %rdx, 16(%rax)
    mov %r8, 24(%rax)
    mov %r9, 32(%rax)
    xor %eax, %eax
    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %rbp
    pop %rbx
    ret

/* An asynchronous exit lands here; resume where the enclave left off. */
.Laep:
    mov $3, %eax                    /* ERESUME */
    enclu

.section .note.GNU-stack, "", @progbits
