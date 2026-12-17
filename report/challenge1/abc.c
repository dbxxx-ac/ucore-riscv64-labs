#include <ulib.h>
#include <stdio.h>

static const unsigned int rounds[] = {200000000, 30000000, 10000000};
static const unsigned int expected[] = {2901053953U, 2630463361U, 818035329U};

int main(void)
{
#ifdef ABC_REVERSE
    const int order[] = {2, 1, 0};
#else
    const int order[] = {0, 1, 2};
#endif
    int pids[3], statuses[3];
    for (int slot = 0; slot < 3; slot++)
    {
        int index = order[slot];
#ifdef LAB6_SCHED_SJF
        int pid = fork_with_burst(rounds[index]);
#else
        int pid = fork();
#endif
        if (pid == 0)
        {
            volatile unsigned int value = 1;
            for (unsigned int step = 0; step < rounds[index]; step++)
            {
                value = value * 1664525U + 1013904223U;
            }
            exit((int)value);
        }
        assert(pid > 0);
        pids[index] = pid;
    }
    for (int slot = 0; slot < 3; slot++)
    {
        int index = order[slot];
        assert(waitpid(pids[index], &statuses[index]) == 0);
    }
    for (int index = 0; index < 3; index++)
    {
        unsigned int checksum = (unsigned int)statuses[index];
        cprintf("RESULT %c %d %u %u\n", 'A' + index, pids[index], rounds[index], checksum);
        assert(checksum == expected[index]);
    }
    return 0;
}
