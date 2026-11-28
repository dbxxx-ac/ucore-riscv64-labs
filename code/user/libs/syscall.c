#include <defs.h>
#include <unistd.h>
#include <syscall.h>

static inline int
syscall(uintptr_t num, uintptr_t arg1, uintptr_t arg2)
{
    register uintptr_t a0 asm("a0") = num;
    register uintptr_t a1 asm("a1") = arg1;
    register uintptr_t a2 asm("a2") = arg2;
    register uintptr_t a3 asm("a3") = 0;
    register uintptr_t a4 asm("a4") = 0;
    register uintptr_t a5 asm("a5") = 0;

    // The kernel restores the argument registers other than the result in a0.
    asm volatile("ecall" : "+r"(a0)
                 : "r"(a1), "r"(a2), "r"(a3), "r"(a4), "r"(a5) : "memory");
    return (int)(intptr_t)a0;
}

int
sys_exit(int64_t error_code) {
    return syscall(SYS_exit, (uintptr_t)error_code, 0);
}

int
sys_fork(void) {
    return syscall(SYS_fork, 0, 0);
}

int
sys_wait(int64_t pid, int *store) {
    return syscall(SYS_wait, (uintptr_t)pid, (uintptr_t)store);
}

int
sys_yield(void) {
    return syscall(SYS_yield, 0, 0);
}

int
sys_kill(int64_t pid) {
    return syscall(SYS_kill, (uintptr_t)pid, 0);
}

int
sys_getpid(void) {
    return syscall(SYS_getpid, 0, 0);
}

int
sys_putc(int64_t c) {
    return syscall(SYS_putc, (uintptr_t)c, 0);
}

int
sys_pgdir(void) {
    return syscall(SYS_pgdir, 0, 0);
}

