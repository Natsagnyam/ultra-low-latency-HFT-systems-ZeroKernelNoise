/* Natska_Rule++ HFT Engine — x86-64 Assembly Primitives
 * Domain: Ultra-low latency, deterministic performance
 */

    .section .note.GNU-stack,"",@progbits

    .text
    .globl natska_pause
    .globl natska_rdtsc
    .globl natska_rdtscp
    .globl natska_mfence
    .globl natska_lfence
    .globl natska_sfence
    .globl natska_clflush
    .globl natska_prefetcht0
    .globl natska_prefetcht1
    .globl natska_prefetcht2
    .globl natska_prefetchnta
    .globl natska_spin_wait
    .globl natska_memory_barrier_release
    .globl natska_memory_barrier_acquire
    .globl natska_cpu_id

    .type natska_pause, @function
    .type natska_rdtsc, @function
    .type natska_rdtscp, @function
    .type natska_mfence, @function
    .type natska_lfence, @function
    .type natska_sfence, @function
    .type natska_clflush, @function
    .type natska_prefetcht0, @function
    .type natska_prefetcht1, @function
    .type natska_prefetcht2, @function
    .type natska_prefetchnta, @function
    .type natska_spin_wait, @function
    .type natska_memory_barrier_release, @function
    .type natska_memory_barrier_acquire, @function
    .type natska_cpu_id, @function

natska_pause:
    pause
    ret

natska_rdtsc:
    rdtsc
    shl     $32, %rdx
    or      %rdx, %rax
    ret

natska_rdtscp:
    rdtscp
    shl     $32, %rdx
    or      %rdx, %rax
    ret

natska_mfence:
    mfence
    ret

natska_lfence:
    lfence
    ret

natska_sfence:
    sfence
    ret

natska_memory_barrier_release:
    sfence
    ret

natska_memory_barrier_acquire:
    lfence
    ret

natska_clflush:
    clflush (%rdi)
    ret

natska_prefetcht0:
    prefetcht0 (%rdi)
    ret

natska_prefetcht1:
    prefetcht1 (%rdi)
    ret

natska_prefetcht2:
    prefetcht2 (%rdi)
    ret

natska_prefetchnta:
    prefetchnta (%rdi)
    ret

natska_spin_wait:
    test    %rdi, %rdi
    jz      .Lspin_done
.Lspin_loop:
    pause
    dec     %rdi
    jnz     .Lspin_loop
.Lspin_done:
    ret

natska_cpu_id:
    mov     $1, %eax
    cpuid
    shr     $24, %ebx
    mov     %ebx, %eax
    ret

    .size natska_pause, .-natska_pause
    .size natska_rdtsc, .-natska_rdtsc
    .size natska_rdtscp, .-natska_rdtscp
    .size natska_mfence, .-natska_mfence
    .size natska_lfence, .-natska_lfence
    .size natska_sfence, .-natska_sfence
    .size natska_clflush, .-natska_clflush
    .size natska_prefetcht0, .-natska_prefetcht0
    .size natska_prefetcht1, .-natska_prefetcht1
    .size natska_prefetcht2, .-natska_prefetcht2
    .size natska_prefetchnta, .-natska_prefetchnta
    .size natska_spin_wait, .-natska_spin_wait
    .size natska_memory_barrier_release, .-natska_memory_barrier_release
    .size natska_memory_barrier_acquire, .-natska_memory_barrier_acquire
    .size natska_cpu_id, .-natska_cpu_id
