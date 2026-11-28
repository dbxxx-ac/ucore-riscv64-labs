#include <error.h>
#include <stdio.h>
#include <string.h>
#include <ulib.h>

#define PAGE_SIZE 4096

static volatile int shared_data __attribute__((aligned(PAGE_SIZE)));
static volatile int singleton __attribute__((aligned(PAGE_SIZE)));
static unsigned char result_pages[2 * PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));
static const char read_only[] = "read only";

static void check_result_bytes(void)
{
    const volatile unsigned char *bytes = result_pages + PAGE_SIZE - 2;
    for (int i = 0; i < 4; i++)
    {
        assert(bytes[i] == 0x5a);
    }
}

int main(void)
{
    volatile int stack_value = 71;
    shared_data = 17;
    singleton = 31;
    memset(result_pages, 0x5a, sizeof(result_pages));
    cprintf("cowtest addresses data=%lx solo=%lx copyout=%lx stack=%lx ro=%lx\n",
            (uintptr_t)&shared_data, (uintptr_t)&singleton,
            (uintptr_t)(result_pages + PAGE_SIZE - 2), (uintptr_t)&stack_value,
            (uintptr_t)read_only);

    int keeper = fork();
    assert(keeper >= 0);
    if (keeper == 0)
    {
        for (;;)
        {
            assert(shared_data == 17 && singleton == 31 && stack_value == 71);
            check_result_bytes();
            yield();
        }
    }

    int writer = fork();
    assert(writer >= 0);
    if (writer == 0)
    {
        assert(shared_data == 17 && stack_value == 71);
        shared_data = 19;
        stack_value = 73;
        assert(shared_data == 19 && stack_value == 73);
        exit(0x12345678);
    }

    // The keeper remains mapped while wait writes across two COW pages.
    int *store = (int *)(result_pages + PAGE_SIZE - 2);
    assert(waitpid(writer, store) == 0);
    int status;
    memcpy(&status, store, sizeof(status));
    assert(status == 0x12345678);
    assert(shared_data == 17 && stack_value == 71);
    shared_data = 23;
    stack_value = 79;
    yield();
    yield();
    assert(kill(keeper) == 0);
    assert(waitpid(keeper, &status) == 0 && status == -E_KILLED);

    // Both earlier children have exited. This untouched page has one mapping.
    singleton = 37;
    assert(singleton == 37 && shared_data == 23 && stack_value == 79);
    cprintf("cowtest isolation, repeated fork, stack and cross-page copyout pass.\n");

    int invalid = fork();
    assert(invalid >= 0);
    if (invalid == 0)
    {
        asm volatile("sb zero, 0(%0)" : : "r"(read_only) : "memory");
        exit(1);
    }
    assert(waitpid(invalid, &status) == 0 && status == -E_KILLED);
    cprintf("cowtest read-only rejection pass.\n");
    cprintf("cowtest pass.\n");
    return 0;
}
