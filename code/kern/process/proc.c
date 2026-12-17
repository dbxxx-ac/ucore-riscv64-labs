#include <proc.h>
#include <kmalloc.h>
#include <string.h>
#include <sync.h>
#include <pmm.h>
#include <error.h>
#include <sched.h>
#include <elf.h>
#include <vmm.h>
#include <trap.h>
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <unistd.h>
#include <sbi.h>

/* ------------- process/thread mechanism design&implementation -------------
(an simplified Linux process/thread mechanism )
introduction:
  ucore implements a simple process/thread mechanism. process contains the independent memory sapce, at least one threads
for execution, the kernel data(for management), processor state (for context switch), files(in lab6), etc. ucore needs to
manage all these details efficiently. In ucore, a thread is just a special kind of process(share process's memory).
------------------------------
process state       :     meaning               -- reason
    PROC_UNINIT     :   uninitialized           -- alloc_proc
    PROC_SLEEPING   :   sleeping                -- try_free_pages, do_wait, do_sleep
    PROC_RUNNABLE   :   runnable(maybe running) -- proc_init, wakeup_proc,
    PROC_ZOMBIE     :   almost dead             -- do_exit

-----------------------------
process state changing:

  alloc_proc                                 RUNNING
      +                                   +--<----<--+
      +                                   + proc_run +
      V                                   +-->---->--+
PROC_UNINIT -- proc_init/wakeup_proc --> PROC_RUNNABLE -- try_free_pages/do_wait/do_sleep --> PROC_SLEEPING --
                                           A      +                                                           +
                                           |      +--- do_exit --> PROC_ZOMBIE                                +
                                           +                                                                  +
                                           -----------------------wakeup_proc----------------------------------
-----------------------------
process relations
parent:           proc->parent  (proc is children)
children:         proc->cptr    (proc is parent)
older sibling:    proc->optr    (proc is younger sibling)
younger sibling:  proc->yptr    (proc is older sibling)
-----------------------------
related syscall for process:
SYS_exit        : process exit,                           -->do_exit
SYS_fork        : create child process, dup mm            -->do_fork-->wakeup_proc
SYS_wait        : wait process                            -->do_wait
SYS_exec        : after fork, process execute a program   -->load a program and refresh the mm
SYS_clone       : create child thread                     -->do_fork-->wakeup_proc
SYS_yield       : process flag itself need resecheduling, -- proc->need_sched=1, then scheduler will rescheule this process
SYS_sleep       : process sleep                           -->do_sleep
SYS_kill        : kill process                            -->do_kill-->proc->flags |= PF_EXITING
                                                                 -->wakeup_proc-->do_wait-->do_exit
SYS_getpid      : get the process's pid

*/

// the process set's list
list_entry_t proc_list;

#define HASH_SHIFT 10
#define HASH_LIST_SIZE (1 << HASH_SHIFT)
#define pid_hashfn(x) (hash32(x, HASH_SHIFT))

// has list for process set based on pid
static list_entry_t hash_list[HASH_LIST_SIZE];

// idle proc
struct proc_struct *idleproc = NULL;
// init proc
struct proc_struct *initproc = NULL;
// current proc
struct proc_struct *current = NULL;

static int nr_process = 0;

void kernel_thread_entry(void);
void forkrets(struct trapframe *tf);
void switch_to(struct context *from, struct context *to);

static void activate_pgdir(uintptr_t root_pa)
{
    asm volatile("" ::: "memory");
    lsatp(root_pa);
    asm volatile("sfence.vma" ::: "memory");
}

void proc_run(struct proc_struct *proc)
{
    if (proc != current)
    {
        bool intr_flag;
        local_intr_save(intr_flag);
        struct proc_struct *prev = current;
        current = proc;
        activate_pgdir(proc->pgdir);
        switch_to(&prev->context, &proc->context);
        local_intr_restore(intr_flag);
    }
}

//lab6 function1-1 2513960 update alloc_proc 

static struct proc_struct *alloc_proc(void)
{
    struct proc_struct *proc = kmalloc(sizeof(*proc));
    if (proc != NULL)
    {
        memset(proc, 0, sizeof(*proc));
        proc->state = PROC_UNINIT;
        proc->pid = -1;
        proc->pgdir = boot_pgdir_pa;
        list_init(&proc->list_link);
        list_init(&proc->hash_link);
        proc->rq = NULL;
        list_init(&proc->run_link);
        proc->time_slice = 0;
        skew_heap_init(&proc->lab6_run_pool);
        proc->lab6_stride = 0;
        proc->lab6_priority = 1;
    }
    return proc;
}

// set_proc_name - set the name of proc
char *
set_proc_name(struct proc_struct *proc, const char *name)
{
    memset(proc->name, 0, sizeof(proc->name));
    return memcpy(proc->name, name, PROC_NAME_LEN);
}

// get_proc_name - get the name of proc
char *
get_proc_name(struct proc_struct *proc)
{
    static char name[PROC_NAME_LEN + 1];
    memset(name, 0, sizeof(name));
    return memcpy(name, proc->name, PROC_NAME_LEN);
}

// set_links - set the relation links of process
static void
set_links(struct proc_struct *proc)
{
    list_add(&proc_list, &(proc->list_link));
    proc->yptr = NULL;
    if ((proc->optr = proc->parent->cptr) != NULL)
    {
        proc->optr->yptr = proc;
    }
    proc->parent->cptr = proc;
    nr_process++;
}

// remove_links - clean the relation links of process
static void
remove_links(struct proc_struct *proc)
{
    list_del(&(proc->list_link));
    if (proc->optr != NULL)
    {
        proc->optr->yptr = proc->yptr;
    }
    if (proc->yptr != NULL)
    {
        proc->yptr->optr = proc->optr;
    }
    else
    {
        proc->parent->cptr = proc->optr;
    }
    nr_process--;
}

// get_pid - alloc a unique pid for process
static int
get_pid(void)
{
    static_assert(MAX_PID > MAX_PROCESS);
    struct proc_struct *proc;
    list_entry_t *list = &proc_list, *le;
    static int next_safe = MAX_PID, last_pid = MAX_PID;
    if (++last_pid >= MAX_PID)
    {
        last_pid = 1;
        goto inside;
    }
    if (last_pid >= next_safe)
    {
    inside:
        next_safe = MAX_PID;
    repeat:
        le = list;
        while ((le = list_next(le)) != list)
        {
            proc = le2proc(le, list_link);
            if (proc->pid == last_pid)
            {
                if (++last_pid >= next_safe)
                {
                    if (last_pid >= MAX_PID)
                    {
                        last_pid = 1;
                    }
                    next_safe = MAX_PID;
                    goto repeat;
                }
            }
            else if (proc->pid > last_pid && next_safe > proc->pid)
            {
                next_safe = proc->pid;
            }
        }
    }
    return last_pid;
}



// forkret -- the first kernel entry point of a new thread/process
// NOTE: the addr of forkret is setted in copy_thread function
//       after switch_to, the current proc will execute here.
static void
forkret(void)
{
    forkrets(current->tf);
}

static void copy_thread(struct proc_struct *proc, uintptr_t stack,
                        struct trapframe *tf)
{
    static_assert(sizeof(struct trapframe) == 36 * REGBYTES);
    static_assert(sizeof(struct trapframe) % 16 == 0);
    static_assert(sizeof(struct trapframe) <= KSTACKSIZE);
    uintptr_t stack_top = proc->kstack + KSTACKSIZE;
    proc->tf = (struct trapframe *)(stack_top - sizeof(*tf));
    memcpy(proc->tf, tf, sizeof(*tf));
    proc->tf->gpr.a0 = 0;
    proc->tf->gpr.sp = trap_in_kernel(tf) ? stack_top : stack;
    proc->context.ra = (uintptr_t)forkret;
    proc->context.sp = (uintptr_t)proc->tf;
}

// hash_proc - add proc into proc hash_list
static void
hash_proc(struct proc_struct *proc)
{
    list_add(hash_list + pid_hashfn(proc->pid), &(proc->hash_link));
}

// unhash_proc - delete proc from proc hash_list
static void
unhash_proc(struct proc_struct *proc)
{
    list_del(&(proc->hash_link));
}

// find_proc - find proc frome proc hash_list according to pid
struct proc_struct *
find_proc(int pid)
{
    if (0 < pid && pid < MAX_PID)
    {
        list_entry_t *list = hash_list + pid_hashfn(pid), *le = list;
        while ((le = list_next(le)) != list)
        {
            struct proc_struct *proc = le2proc(le, hash_link);
            if (proc->pid == pid)
            {
                return proc;
            }
        }
    }
    return NULL;
}


// setup_kstack - alloc pages with size KSTACKPAGE as process kernel stack
static int
setup_kstack(struct proc_struct *proc)
{
    struct Page *page = alloc_pages(KSTACKPAGE);
    if (page != NULL)
    {
        proc->kstack = (uintptr_t)page2kva(page);
        return 0;
    }
    return -E_NO_MEM;
}

// put_kstack - free the memory space of process kernel stack
static void
put_kstack(struct proc_struct *proc)
{
    free_pages(kva2page((void *)(proc->kstack)), KSTACKPAGE);
}

// setup_pgdir - alloc one page as PDT
static int
setup_pgdir(struct mm_struct *mm)
{
    struct Page *page;
    if ((page = alloc_page()) == NULL)
    {
        return -E_NO_MEM;
    }
    pde_t *pgdir = page2kva(page);
    memcpy(pgdir, boot_pgdir_va, PGSIZE);

    mm->pgdir = pgdir;
    return 0;
}

// put_pgdir - free the memory space of PDT
static void
put_pgdir(struct mm_struct *mm)
{
    free_page(kva2page(mm->pgdir));
}

int kernel_thread(int (*fn)(void *), void *arg, uint32_t clone_flags)
{
    struct trapframe tf;
    memset(&tf, 0, sizeof(tf));
    tf.gpr.s0 = (uintptr_t)fn;
    tf.gpr.s1 = (uintptr_t)arg;
    tf.epc = (uintptr_t)kernel_thread_entry;
    tf.status = (read_csr(sstatus) | SSTATUS_SPP | SSTATUS_SPIE) & ~SSTATUS_SIE;
    return do_fork(clone_flags | CLONE_VM, 0, &tf);
}

static void destroy_user_mm(struct mm_struct *mm)
{
    if (mm->pgdir != NULL)
    {
        for (size_t root_index = PDX1(USERBASE); root_index <= PDX1(USERTOP - 1); root_index++)
        {
            pde_t root_entry = mm->pgdir[root_index];
            if (!(root_entry & PTE_V) || root_entry == boot_pgdir_va[root_index])
            {
                continue;
            }
            uintptr_t start = root_index * (uintptr_t)PDSIZE;
            unmap_range(mm->pgdir, start < USERBASE ? USERBASE : start,
                        start + PDSIZE);

            pde_t *middle = KADDR(PDE_ADDR(root_entry));
            for (size_t middle_index = 0; middle_index < NPDEENTRY; middle_index++)
            {
                if (middle[middle_index] & PTE_V)
                {
                    free_page(pde2page(middle[middle_index]));
                }
            }
            free_page(pde2page(root_entry));
        }
        put_pgdir(mm);
    }
    mm_destroy(mm);
}

static int copy_mm(uint32_t clone_flags, struct proc_struct *proc)
{
    struct mm_struct *mm = current->mm;
    if (mm == NULL)
    {
        return 0;
    }
    if (!(clone_flags & CLONE_VM))
    {
        struct mm_struct *new_mm = mm_create();
        if (new_mm == NULL)
        {
            return -E_NO_MEM;
        }
        int ret = setup_pgdir(new_mm);
        if (ret == 0)
        {
            ret = dup_mmap(new_mm, mm);
        }
        if (ret != 0)
        {
            destroy_user_mm(new_mm);
            return ret;
        }
        asm volatile("fence.i" ::: "memory");
        mm = new_mm;
    }

    bool intr_flag;
    local_intr_save(intr_flag);
    mm_count_inc(mm);
    proc->mm = mm;
    proc->pgdir = PADDR(mm->pgdir);
    local_intr_restore(intr_flag);
    return 0;
}

static int fork_common(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf,
                       uint32_t burst)
{
    if (nr_process >= MAX_PROCESS)
    {
        return -E_NO_FREE_PROC;
    }
    struct proc_struct *proc = alloc_proc();
    if (proc == NULL)
    {
        return -E_NO_MEM;
    }
    proc->parent = current;
#ifdef LAB6_SCHED_SJF
    proc->sjf_burst = burst;
#endif

    int ret = setup_kstack(proc);
    if (ret != 0)
    {
        goto free_proc;
    }
    ret = copy_mm(clone_flags, proc);
    if (ret != 0)
    {
        goto free_stack;
    }
    copy_thread(proc, stack, tf);

    bool intr_flag;
    local_intr_save(intr_flag);
    if (nr_process >= MAX_PROCESS)
    {
        struct mm_struct *mm = proc->mm;
        bool last = mm != NULL && mm_count_dec(mm) == 0;
        local_intr_restore(intr_flag);
        if (last)
        {
            destroy_user_mm(mm);
        }
        ret = -E_NO_FREE_PROC;
        goto free_stack;
    }
    ret = proc->pid = get_pid();
    hash_proc(proc);
    set_links(proc);
    wakeup_proc(proc);
    local_intr_restore(intr_flag);
    return ret;

free_stack:
    put_kstack(proc);
free_proc:
    kfree(proc);
    return ret;
}

int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf)
{
    return fork_common(clone_flags, stack, tf, 0);
}

#ifdef LAB6_SCHED_SJF
int do_fork_with_burst(struct trapframe *tf, uint64_t hint)
{
    if (hint > 0x7fffffffU)
    {
        return -E_INVAL;
    }
    return fork_common(0, tf->gpr.sp, tf, (uint32_t)hint);
}
#endif

static bool proc_buffer_ok(struct mm_struct *mm, uintptr_t addr, size_t len,
                           bool write)
{
    if (!user_mem_check(mm, addr, len, write))
    {
        return 0;
    }
    if (mm == NULL)
    {
        return 1;
    }
    if (mm->pgdir == NULL)
    {
        return 0;
    }
    const pte_t needed = PTE_V | PTE_U | PTE_R;
    for (uintptr_t va = ROUNDDOWN(addr, PGSIZE); va < addr + len; va += PGSIZE)
    {
        pte_t *pte = get_pte(mm->pgdir, va, 0);
        if (pte == NULL || (*pte & needed) != needed || (write && !(*pte & PTE_W)))
        {
            return 0;
        }
    }
    return 1;
}

static void wake_child_waiter(struct proc_struct *proc)
{
    if (proc->state == PROC_SLEEPING && proc->wait_state == WT_CHILD)
    {
        wakeup_proc(proc);
    }
}

int do_exit(int error_code)
{
    struct proc_struct *proc = current;
    if (proc == idleproc || proc == initproc)
    {
        panic("do_exit: cannot exit idle or init");
    }

    bool intr_flag;
    local_intr_save(intr_flag);
    struct mm_struct *mm = proc->mm;
    if (mm != NULL)
    {
        activate_pgdir(boot_pgdir_pa);
        proc->pgdir = boot_pgdir_pa;
        proc->mm = NULL;
        if (mm_count_dec(mm) == 0)
        {
            destroy_user_mm(mm);
        }
    }

    proc->exit_code = error_code;
    proc->wait_state = 0;
    proc->state = PROC_ZOMBIE;
    wake_child_waiter(proc->parent);
    while (proc->cptr != NULL)
    {
        struct proc_struct *child = proc->cptr;
        proc->cptr = child->optr;
        if (proc->cptr != NULL)
        {
            proc->cptr->yptr = NULL;
        }
        child->parent = initproc;
        child->yptr = NULL;
        child->optr = initproc->cptr;
        if (child->optr != NULL)
        {
            child->optr->yptr = child;
        }
        initproc->cptr = child;
        if (child->state == PROC_ZOMBIE)
        {
            wake_child_waiter(initproc);
        }
    }

    schedule();
    local_intr_restore(intr_flag);
    panic("do_exit: zombie resumed");
}

int do_wait(int pid, int *code_store)
{
    bool intr_flag;
    local_intr_save(intr_flag);
    for (;;)
    {
        if (current->flags & PF_EXITING)
        {
            local_intr_restore(intr_flag);
            return do_exit(-E_KILLED);
        }
        struct proc_struct *child = pid == 0 ? current->cptr : find_proc(pid);
        bool has_child = 0;
        while (child != NULL)
        {
            if (child->parent == current && child != current &&
                child != idleproc && child != initproc)
            {
                has_child = 1;
                if (child->state == PROC_ZOMBIE)
                {
                    break;
                }
            }
            child = pid == 0 ? child->optr : NULL;
        }
        if (!has_child)
        {
            local_intr_restore(intr_flag);
            return -E_BAD_PROC;
        }
        if (code_store != NULL &&
            !proc_buffer_ok(current->mm, (uintptr_t)code_store, sizeof(*code_store), 1))
        {
            local_intr_restore(intr_flag);
            return -E_INVAL;
        }
        if (child != NULL)
        {
            if (code_store != NULL)
            {
                memcpy(code_store, &child->exit_code, sizeof(*code_store));
            }
            unhash_proc(child);
            remove_links(child);
            local_intr_restore(intr_flag);
            put_kstack(child);
            kfree(child);
            return 0;
        }

        current->wait_state = WT_CHILD;
        current->state = PROC_SLEEPING;
        schedule();
    }
}

int do_yield(void)
{
    current->need_resched = 1;
    return 0;
}

int do_kill(int pid)
{
    bool intr_flag;
    local_intr_save(intr_flag);
    struct proc_struct *proc = find_proc(pid);
    int ret = -E_INVAL;
    if (proc != NULL && proc != idleproc && proc != initproc)
    {
        ret = -E_KILLED;
        if (!(proc->flags & PF_EXITING) && proc->state != PROC_ZOMBIE)
        {
            proc->flags |= PF_EXITING;
            if (proc->state == PROC_SLEEPING && (proc->wait_state & WT_INTERRUPTED))
            {
                wakeup_proc(proc);
            }
            ret = 0;
        }
    }
    local_intr_restore(intr_flag);
    return ret;
}



#define EXEC_MAX_FILE (8 * 1024 * 1024)
#define EXEC_MAX_MAPPED (32 * 1024 * 1024)
#define EXEC_MAX_PHNUM 128

static struct Page *alloc_image_page(struct mm_struct *mm, uintptr_t va,
                                     uint32_t perm)
{
    struct Page *page = pgdir_alloc_page(mm->pgdir, va, perm);
    if (page != NULL)
    {
        pde_t *root = &mm->pgdir[PDX1(va)];
        pde_t *middle = KADDR(PDE_ADDR(*root));
        *root &= ~PTE_U;
        middle[PDX0(va)] &= ~PTE_U;
        memset(page2kva(page), 0, PGSIZE);
    }
    return page;
}

static int load_segment(struct mm_struct *mm, const unsigned char *binary,
                        size_t size, const struct proghdr *ph, size_t *mapped)
{
    if (ph->p_filesz > ph->p_memsz || ph->p_offset > size ||
        ph->p_filesz > size - ph->p_offset)
    {
        return -E_INVAL_ELF;
    }
    if (ph->p_memsz == 0)
    {
        return 0;
    }
    uintptr_t stack_base = USTACKTOP - USTACKSIZE;
    if (ph->p_va < USERBASE || ph->p_va >= stack_base ||
        ph->p_memsz > stack_base - ph->p_va ||
        (ph->p_align > 1 &&
         ((ph->p_align & (ph->p_align - 1)) != 0 ||
          ph->p_va % ph->p_align != ph->p_offset % ph->p_align)))
    {
        return -E_INVAL_ELF;
    }

    uintptr_t start = ROUNDDOWN(ph->p_va, PGSIZE);
    uintptr_t end = ROUNDUP(ph->p_va + ph->p_memsz, PGSIZE);
    if (end - start > EXEC_MAX_MAPPED - *mapped)
    {
        return -E_TOO_BIG;
    }
    list_entry_t *head = &mm->mmap_list;
    for (list_entry_t *le = list_next(head); le != head; le = list_next(le))
    {
        struct vma_struct *vma = le2vma(le, list_link);
        if (start < vma->vm_end && vma->vm_start < end)
        {
            return -E_INVAL_ELF;
        }
    }

    uint32_t vm_flags = 0, perm = PTE_U | PTE_A;
    if (ph->p_flags & ELF_PF_W)
    {
        vm_flags |= VM_WRITE | VM_READ;
        perm |= PTE_W | PTE_R | PTE_D;
    }
    if (ph->p_flags & ELF_PF_R)
    {
        vm_flags |= VM_READ;
        perm |= PTE_R;
    }
    if (ph->p_flags & ELF_PF_X)
    {
        vm_flags |= VM_EXEC;
        perm |= PTE_X;
    }
    if (vm_flags == 0)
    {
        return -E_INVAL_ELF;
    }
    int ret = mm_map(mm, start, end - start, vm_flags, NULL);
    if (ret != 0)
    {
        return ret;
    }
    *mapped += end - start;

    uintptr_t file_end = ph->p_va + ph->p_filesz;
    for (uintptr_t va = start; va < end; va += PGSIZE)
    {
        struct Page *page = alloc_image_page(mm, va, perm);
        if (page == NULL)
        {
            return -E_NO_MEM;
        }
        uintptr_t first = va < ph->p_va ? ph->p_va : va;
        uintptr_t last = va + PGSIZE < file_end ? va + PGSIZE : file_end;
        if (first < last)
        {
            memcpy((unsigned char *)page2kva(page) + (first - va),
                   binary + ph->p_offset + (first - ph->p_va), last - first);
        }
    }
    return 0;
}

static int load_icode(const unsigned char *binary, size_t size,
                      struct mm_struct **result, uintptr_t *entry)
{
    enum { ELFCLASS64 = 2, ELFDATA2LSB = 1, EV_CURRENT = 1, ET_EXEC = 2,
           EM_RISCV = 243, PT_DYNAMIC = 2, PT_INTERP = 3 };
    struct elfhdr elf;
    if (size < sizeof(elf))
    {
        return -E_INVAL_ELF;
    }
    memcpy(&elf, binary, sizeof(elf));
    if (elf.e_magic != ELF_MAGIC || elf.e_elf[0] != ELFCLASS64 ||
        elf.e_elf[1] != ELFDATA2LSB || elf.e_elf[2] != EV_CURRENT ||
        elf.e_version != EV_CURRENT || elf.e_type != ET_EXEC ||
        elf.e_machine != EM_RISCV || elf.e_ehsize != sizeof(elf) ||
        elf.e_phentsize != sizeof(struct proghdr) || elf.e_phnum == 0 ||
        elf.e_phnum > EXEC_MAX_PHNUM || elf.e_phoff < sizeof(elf) ||
        elf.e_phoff > size || elf.e_phnum > (size - elf.e_phoff) / elf.e_phentsize ||
        (elf.e_entry & 1) != 0)
    {
        return -E_INVAL_ELF;
    }

    struct mm_struct *mm = mm_create();
    if (mm == NULL)
    {
        return -E_NO_MEM;
    }
    int ret = setup_pgdir(mm);
    if (ret != 0)
    {
        goto fail;
    }
    bool entry_in_text = 0;
    size_t mapped = USTACKSIZE;
    for (size_t index = 0; index < elf.e_phnum; index++)
    {
        struct proghdr ph;
        memcpy(&ph, binary + elf.e_phoff + index * sizeof(ph), sizeof(ph));
        if (ph.p_type == PT_INTERP || ph.p_type == PT_DYNAMIC)
        {
            ret = -E_INVAL_ELF;
            goto fail;
        }
        if (ph.p_type != ELF_PT_LOAD)
        {
            continue;
        }
        ret = load_segment(mm, binary, size, &ph, &mapped);
        if (ret != 0)
        {
            goto fail;
        }
        if ((ph.p_flags & ELF_PF_X) && elf.e_entry >= ph.p_va &&
            elf.e_entry - ph.p_va < ph.p_memsz)
        {
            entry_in_text = 1;
        }
    }
    if (!entry_in_text)
    {
        ret = -E_INVAL_ELF;
        goto fail;
    }

    uintptr_t stack_base = USTACKTOP - USTACKSIZE;
    ret = mm_map(mm, stack_base, USTACKSIZE, VM_READ | VM_WRITE | VM_STACK, NULL);
    if (ret != 0)
    {
        goto fail;
    }
    for (uintptr_t va = stack_base + PGSIZE; va < USTACKTOP; va += PGSIZE)
    {
        if (alloc_image_page(mm, va, PTE_U | PTE_R | PTE_W | PTE_A | PTE_D) == NULL)
        {
            ret = -E_NO_MEM;
            goto fail;
        }
    }
    *result = mm;
    *entry = elf.e_entry;
    return 0;

fail:
    destroy_user_mm(mm);
    return ret;
}

int do_execve(const char *name, size_t len, unsigned char *binary, size_t size)
{
    if (current == NULL || current->tf == NULL || size == 0)
    {
        return -E_INVAL;
    }
    if (size > EXEC_MAX_FILE || len > PGSIZE)
    {
        return -E_TOO_BIG;
    }
    struct mm_struct *old_mm = current->mm;
    if ((len != 0 && !proc_buffer_ok(old_mm, (uintptr_t)name, len, 0)) ||
        !proc_buffer_ok(old_mm, (uintptr_t)binary, size, 0))
    {
        return -E_INVAL;
    }

    char saved_name[PROC_NAME_LEN + 1] = {0};
    if (len != 0)
    {
        memcpy(saved_name, name, len < PROC_NAME_LEN ? len : PROC_NAME_LEN);
    }

    struct mm_struct *new_mm;
    uintptr_t entry;
    int ret = load_icode(binary, size, &new_mm, &entry);
    if (ret != 0)
    {
        return ret;
    }

    bool intr_flag;
    local_intr_save(intr_flag);
    if (old_mm != NULL)
    {
        activate_pgdir(boot_pgdir_pa);
        if (mm_count_dec(old_mm) == 0)
        {
            destroy_user_mm(old_mm);
        }
    }
    set_mm_count(new_mm, 1);
    current->mm = new_mm;
    current->pgdir = PADDR(new_mm->pgdir);
    activate_pgdir(current->pgdir);
    asm volatile("fence.i" ::: "memory");

    struct trapframe *tf = current->tf;
    memset(tf, 0, sizeof(*tf));
    tf->gpr.sp = USTACKTOP;
    tf->epc = entry;
    tf->status = (read_csr(sstatus) | SSTATUS_SPIE | SSTATUS_SUM) &
                 ~(SSTATUS_SPP | SSTATUS_SIE);
    set_proc_name(current, saved_name);
    local_intr_restore(intr_flag);
    return 0;
}

static int kernel_execve(const char *name, unsigned char *binary, size_t size)
{
    struct trapframe tf;
    struct trapframe *old_tf = current->tf;
    bool intr_flag;
    local_intr_save(intr_flag);
    current->tf = &tf;
    int ret = do_execve(name, strlen(name), binary, size);
    if (ret != 0)
    {
        current->tf = old_tf;
        local_intr_restore(intr_flag);
        return ret;
    }

    uintptr_t stack_top = current->kstack + KSTACKSIZE;
    current->tf = (struct trapframe *)(stack_top - sizeof(tf));
    asm volatile(
        "mv t0, %[src_end]\n"
        "mv t1, %[stack_top]\n"
        "mv a0, %[frame]\n"
        "1:\n"
        "addi t0, t0, -8\n"
        "addi t1, t1, -8\n"
        "ld t2, 0(t0)\n"
        "sd t2, 0(t1)\n"
        "bne t1, a0, 1b\n"
        "tail forkrets"
        :
        : [src_end] "r" (&tf + 1), [stack_top] "r" (stack_top),
          [frame] "r" (current->tf)
        : "a0", "t0", "t1", "t2", "memory");
    __builtin_unreachable();
}

#define __KERNEL_EXECVE(name, binary, size) ({           \
    cprintf("kernel_execve: pid = %d, name = \"%s\".\n", \
            current->pid, name);                         \
    kernel_execve(name, binary, (size_t)(size));         \
})

#define KERNEL_EXECVE(x) ({                                    \
    extern unsigned char _binary_obj___user_##x##_out_start[], \
        _binary_obj___user_##x##_out_size[];                   \
    __KERNEL_EXECVE(#x, _binary_obj___user_##x##_out_start,    \
                    _binary_obj___user_##x##_out_size);        \
})

#define __KERNEL_EXECVE2(x, xstart, xsize) ({   \
    extern unsigned char xstart[], xsize[];     \
    __KERNEL_EXECVE(#x, xstart, (size_t)xsize); \
})

#define KERNEL_EXECVE2(x, xstart, xsize) __KERNEL_EXECVE2(x, xstart, xsize)

static int user_main(void *arg)
{
#ifdef TEST
    int ret = KERNEL_EXECVE2(TEST, TESTSTART, TESTSIZE);
#else
    int ret = KERNEL_EXECVE(hello);
#endif
    cprintf("user_main: exec failed (%e)\n", ret);
    return ret;
}

static int init_main(void *arg)
{
    size_t live_before = kallocated();
    size_t pool_before = kmalloc_pool_pages();
    size_t free_before = nr_free_pages();
    int pid = kernel_thread(user_main, NULL, 0);
    if (pid < 0)
    {
        panic("init_main: cannot create user thread (%e)", pid);
    }
    int ret;
    do
    {
        ret = do_wait(0, NULL);
    } while (ret == 0);
    if (ret != -E_BAD_PROC)
    {
        panic("init_main: wait failed (%e)", ret);
    }
    cprintf("all user-mode processes have quit.\n");
    size_t live_after = kallocated();
    size_t pool_after = kmalloc_pool_pages();
    size_t free_after = nr_free_pages();
    cprintf("init resources: live bytes %lu -> %lu, pool pages %lu -> %lu, free pages %lu -> %lu\n",
            live_before, live_after, pool_before, pool_after, free_before, free_after);
    if (nr_process != 2 || current->cptr != NULL || live_before != live_after ||
        free_before + pool_before != free_after + pool_after)
    {
        panic("init: resource accounting mismatch after child reaping");
    }
    cprintf("init check memory pass.\n");
#ifdef DEBUG_GRADE
    sbi_shutdown();
#endif

    for (;;)
    {
        bool intr_flag;
        local_intr_save(intr_flag);
        current->wait_state = WT_CHILD;
        current->state = PROC_SLEEPING;
        schedule();
        local_intr_restore(intr_flag);
        while (do_wait(0, NULL) == 0)
        {
        }
    }
}

void proc_init(void)
{
    list_init(&proc_list);
    for (size_t index = 0; index < HASH_LIST_SIZE; index++)
    {
        list_init(&hash_list[index]);
    }
    idleproc = alloc_proc();
    if (idleproc == NULL)
    {
        panic("proc_init: cannot allocate idleproc");
    }
    idleproc->state = PROC_RUNNABLE;
    idleproc->pid = 0;
    idleproc->kstack = (uintptr_t)bootstack;
    idleproc->need_resched = 1;
    set_proc_name(idleproc, "idle");
    nr_process = 1;
    current = idleproc;

    int pid = kernel_thread(init_main, NULL, 0);
    initproc = find_proc(pid);
    if (pid != 1 || initproc == NULL)
    {
        panic("proc_init: cannot create PID 1 (%d)", pid);
    }
    set_proc_name(initproc, "init");
}

void cpu_idle(void)
{
    for (;;)
    {
        if (current->need_resched)
        {
            schedule();
        }
    }
}


// For lab6, set the process's priority (bigger value will get more CPU time)
void lab6_set_priority(uint32_t priority)
{
    cprintf("set priority to %d\n", priority);
    if (priority == 0)
        current->lab6_priority = 1;
    else
        current->lab6_priority = priority;
}
