#include <defs.h>
#include <list.h>
#include <proc.h>
#include <assert.h>
#include <default_sched.h>
#include <stdio.h>

//lab6 function3 2513513

#define BIG_STRIDE 0x7fffffffU

static int stride_compare(void *left, void *right)
{
    struct proc_struct *first = le2proc(left, lab6_run_pool);
    struct proc_struct *second = le2proc(right, lab6_run_pool);
    int32_t diff = (int32_t)(first->lab6_stride - second->lab6_stride);
    return (diff > 0) - (diff < 0);
}

static void stride_init(struct run_queue *rq)
{
    list_init(&rq->run_list);
    rq->lab6_run_pool = NULL;
    rq->proc_num = 0;
    rq->max_time_slice = MAX_TIME_SLICE;
}

static void stride_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == NULL);
    if (proc != current && proc->state == PROC_RUNNABLE)
    {
        if (rq->lab6_run_pool != NULL)
        {
            proc->lab6_stride = le2proc(rq->lab6_run_pool, lab6_run_pool)->lab6_stride;
        }
        else if (current != NULL && current != idleproc)
        {
            proc->lab6_stride = current->lab6_stride;
        }
    }
    if (proc->time_slice <= 0 || proc->time_slice > rq->max_time_slice)
    {
        proc->time_slice = rq->max_time_slice;
    }
    rq->lab6_run_pool = skew_heap_insert(rq->lab6_run_pool, &proc->lab6_run_pool,
                                         stride_compare);
    proc->rq = rq;
    rq->proc_num++;
}

static void stride_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == rq && rq->proc_num > 0);
    rq->lab6_run_pool = skew_heap_remove(rq->lab6_run_pool, &proc->lab6_run_pool,
                                         stride_compare);
    skew_heap_init(&proc->lab6_run_pool);
    proc->rq = NULL;
    rq->proc_num--;
}

static struct proc_struct *stride_pick_next(struct run_queue *rq)
{
    if (rq->lab6_run_pool == NULL)
    {
        return NULL;
    }
    struct proc_struct *proc = le2proc(rq->lab6_run_pool, lab6_run_pool);
    uint32_t priority = proc->lab6_priority;
    uint32_t step = priority == 0 ? BIG_STRIDE : BIG_STRIDE / priority;
    proc->lab6_stride += step == 0 ? 1 : step;
    return proc;
}

static void stride_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    if (proc->time_slice > 0)
    {
        proc->time_slice--;
    }
    if (proc->time_slice <= 0)
    {
        proc->need_resched = 1;
    }
}

struct sched_class stride_sched_class = {
    .name = "stride_scheduler",
    .init = stride_init,
    .enqueue = stride_enqueue,
    .dequeue = stride_dequeue,
    .pick_next = stride_pick_next,
    .proc_tick = stride_proc_tick,
};
