#include <assert.h>
#include <default_sched.h>
#include <proc.h>

static void fifo_init(struct run_queue *rq)
{
    list_init(&rq->run_list);
    rq->proc_num = 0;
}

static void fifo_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == NULL && list_empty(&proc->run_link));
    list_add_before(&rq->run_list, &proc->run_link);
    proc->rq = rq;
    rq->proc_num++;
}

static void fifo_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == rq && !list_empty(&proc->run_link) && rq->proc_num > 0);
    list_del_init(&proc->run_link);
    proc->rq = NULL;
    rq->proc_num--;
}

static struct proc_struct *fifo_pick_next(struct run_queue *rq)
{
    if (list_empty(&rq->run_list))
    {
        return NULL;
    }
    return le2proc(list_next(&rq->run_list), run_link);
}

static void fifo_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    (void)rq;
    (void)proc;
}

struct sched_class fifo_sched_class = {
    .name = "FIFO_scheduler",
    .init = fifo_init,
    .enqueue = fifo_enqueue,
    .dequeue = fifo_dequeue,
    .pick_next = fifo_pick_next,
    .proc_tick = fifo_proc_tick,
};

#ifdef LAB6_SCHED_SJF
static struct proc_struct *sjf_pick_next(struct run_queue *rq)
{
    struct proc_struct *best = NULL;
    list_entry_t *head = &rq->run_list;
    for (list_entry_t *link = list_next(head); link != head; link = list_next(link))
    {
        struct proc_struct *candidate = le2proc(link, run_link);
        if (best == NULL || (candidate->sjf_burst != 0 &&
            (best->sjf_burst == 0 || candidate->sjf_burst < best->sjf_burst)))
        {
            best = candidate;
        }
    }
    return best;
}

struct sched_class sjf_sched_class = {
    .name = "SJF_scheduler",
    .init = fifo_init,
    .enqueue = fifo_enqueue,
    .dequeue = fifo_dequeue,
    .pick_next = sjf_pick_next,
    .proc_tick = fifo_proc_tick,
};
#endif
