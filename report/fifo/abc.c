#include <ulib.h>
#include <stdio.h>

static const unsigned int rounds[] = {200000000, 30000000, 10000000};

int main(void)
{
    int pids[3];
    for (int index = 0; index < 3; index++)
    {
        int pid = fork();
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
        cprintf("ready %c pid=%d ms=%u\n", 'A' + index, pid, gettime_msec());
    }

    for (int index = 0; index < 3; index++)
    {
        int status = -1;
        assert(waitpid(pids[index], &status) == 0 && status == 0);
    }
    cprintf("ABC reaped\n");
    return 0;
}
