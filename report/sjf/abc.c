#include <ulib.h>
#include <stdio.h>
#include <error.h>

static const unsigned int rounds[] = {200000000, 30000000, 10000000};

static void run_batch(const char *name, const unsigned int *hints)
{
    cprintf("batch %s\n", name);
    int pids[3];
    for (int index = 0; index < 3; index++)
    {
        unsigned int hint = hints == NULL ? 0 : hints[index];
        int pid = hints == NULL ? fork() : fork_with_burst(hint);
        if (pid == 0)
        {
            unsigned int start = gettime_msec();
            cprintf("start %c pid=%d ms=%u\n", 'A' + index, getpid(), start);
            volatile unsigned int value = 1;
            unsigned int begin = gettime_msec();
            for (unsigned int step = 0; step < rounds[index]; step++)
            {
                value = value * 1664525U + 1013904223U;
            }
            unsigned int finish = gettime_msec();
            cprintf("finish %c ms=%u work_ms=%u checksum=%u\n",
                    'A' + index, finish, finish - begin, value);
            exit(0);
        }
        assert(pid > 0);
        pids[index] = pid;
        cprintf("ready %c pid=%d hint=%u ms=%u\n", 'A' + index, pid, hint, gettime_msec());
    }

    for (int index = 0; index < 3; index++)
    {
        int status = -1;
        assert(waitpid(pids[index], &status) == 0 && status == 0);
    }
    cprintf("ABC reaped\n");
}

int main(void)
{
    static const unsigned int equal[] = {100, 100, 100};
    static const unsigned int mixed[] = {0, 30000000, 0};
    run_batch("rounds", rounds);
    run_batch("equal", equal);
    run_batch("plain", NULL);
    run_batch("mixed", mixed);
    assert(fork_with_burst(0x80000000ULL) == -E_INVAL);
    assert(fork_with_burst(0x100000001ULL) == -E_INVAL);
    assert(fork_with_burst((uint64_t)-1) == -E_INVAL);
    assert(wait() == -E_BAD_PROC);
    cprintf("invalid hints rejected, no child\n");
    return 0;
}
