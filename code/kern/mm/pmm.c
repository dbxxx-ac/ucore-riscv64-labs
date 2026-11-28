#include <default_pmm.h>
#include <defs.h>
#include <error.h>
#include <kmalloc.h>
#include <memlayout.h>
#include <mmu.h>
#include <pmm.h>
#include <sbi.h>
#include <dtb.h>
#include <stdio.h>
#include <string.h>
#include <sync.h>
#include <vmm.h>
#include <riscv.h>
#include <proc.h>
#include <cow_test.h>

// virtual address of physical page array
struct Page *pages;
// amount of physical memory (in pages)
size_t npage = 0;
// The kernel image is mapped at VA=KERNBASE and PA=info.base
uint_t va_pa_offset;
// memory starts at 0x80000000 in RISC-V
const size_t nbase = DRAM_BASE / PGSIZE;

// virtual address of boot-time page directory
pde_t *boot_pgdir_va = NULL;
// physical address of boot-time page directory
uintptr_t boot_pgdir_pa;

// physical memory management
const struct pmm_manager *pmm_manager;

static void check_alloc_page(void);
static void check_pgdir(void);
static void check_boot_pgdir(void);

// init_pmm_manager - initialize a pmm_manager instance
static void init_pmm_manager(void)
{
    pmm_manager = &default_pmm_manager;
    cprintf("memory management: %s\n", pmm_manager->name);
    pmm_manager->init();
}

// init_memmap - call pmm->init_memmap to build Page struct for free memory
static void init_memmap(struct Page *base, size_t n)
{
    pmm_manager->init_memmap(base, n);
}

// alloc_pages - call pmm->alloc_pages to allocate a continuous n*PAGESIZE
// memory
struct Page *alloc_pages(size_t n)
{
    struct Page *page = NULL;
    bool intr_flag;
    local_intr_save(intr_flag);
    {
        page = pmm_manager->alloc_pages(n);
    }
    local_intr_restore(intr_flag);
    return page;
}

// free_pages - call pmm->free_pages to free a continuous n*PAGESIZE memory
void free_pages(struct Page *base, size_t n)
{
    bool intr_flag;
    local_intr_save(intr_flag);
    {
        pmm_manager->free_pages(base, n);
    }
    local_intr_restore(intr_flag);
}

// nr_free_pages - call pmm->nr_free_pages to get the size (nr*PAGESIZE)
// of current free memory
size_t nr_free_pages(void)
{
    size_t ret;
    bool intr_flag;
    local_intr_save(intr_flag);
    {
        ret = pmm_manager->nr_free_pages();
    }
    local_intr_restore(intr_flag);
    return ret;
}

//lab2 请补充你在lab2中的代码

static void page_init(void) {
    extern char end[];
    uint64_t base = get_memory_base();
    uint64_t size = get_memory_size();
    const uint64_t address_max = ~(uint64_t)0;

    if (size == 0 || base > address_max - size) {
        panic("page_init: invalid DTB memory range");
    }
    // The boot mapping and descriptor indices assume this single DRAM base.
    if (base != DRAM_BASE) {
        panic("page_init: unsupported DRAM base 0x%016lx", base);
    }
    uint64_t detected_end = base + size;
    cprintf("page_init: detected RAM [0x%016lx, 0x%016lx)\n",
            base, detected_end);
    const uintptr_t kernel_begin_pa = KERNBASE - PHYSICAL_MEMORY_OFFSET;
    const uintptr_t physical_memory_end = KERNTOP - PHYSICAL_MEMORY_OFFSET;
    uintptr_t managed_end = ROUNDDOWN(
        detected_end < physical_memory_end ? detected_end : physical_memory_end,
        PGSIZE);
    if (managed_end <= kernel_begin_pa) {
        panic("page_init: RAM does not cover the kernel");
    }

    va_pa_offset = PHYSICAL_MEMORY_OFFSET;
    uintptr_t kernel_end = (uintptr_t)end;
    if (kernel_end < KERNBASE || kernel_end > address_max - (PGSIZE - 1)) {
        panic("page_init: invalid kernel end address");
    }
    uintptr_t descriptors_va = ROUNDUP(kernel_end, PGSIZE);
    uintptr_t descriptors_pa = PADDR(descriptors_va);
    npage = managed_end / PGSIZE;
    size_t count = npage - nbase;
    if (descriptors_pa >= managed_end ||
        count > (managed_end - descriptors_pa) / sizeof(struct Page)) {
        panic("page_init: RAM cannot hold page descriptors");
    }
    // The preceding division also bounds the multiplication and addition.
    uintptr_t descriptors_end = descriptors_pa + count * sizeof(struct Page);
    if (descriptors_end > address_max - (PGSIZE - 1)) {
        panic("page_init: page alignment overflow");
    }
    uintptr_t free_begin = ROUNDUP(descriptors_end, PGSIZE);
    if (free_begin >= managed_end) {
        panic("page_init: no complete free pages");
    }

    pages = (struct Page *)descriptors_va;
    for (size_t i = 0; i < count; i++) {
        memset(&pages[i], 0, sizeof(struct Page));
        SetPageReserved(&pages[i]);
    }
    size_t free_count = (managed_end - free_begin) / PGSIZE;
    init_memmap(pa2page(free_begin), free_count);
    cprintf("page_init: managed end 0x%016lx, npage %lu, descriptors %lu\n",
            managed_end, npage, count);
    cprintf("page_init: descriptors VA 0x%016lx, PA [0x%016lx, 0x%016lx)\n",
            descriptors_va, descriptors_pa, descriptors_end);
    cprintf("page_init: free RAM [0x%016lx, 0x%016lx), %lu pages\n",
            free_begin, managed_end, free_count);
}

// boot_map_segment - setup&enable the paging mechanism
// parameters
//  la:   linear address of this memory need to map (after x86 segment map)
//  size: memory size
//  pa:   physical address of this memory
//  perm: permission of this memory
static void boot_map_segment(pde_t *pgdir, uintptr_t la, size_t size,
                             uintptr_t pa, uint32_t perm)
{
    assert(PGOFF(la) == PGOFF(pa));
    size_t n = ROUNDUP(size + PGOFF(la), PGSIZE) / PGSIZE;
    la = ROUNDDOWN(la, PGSIZE);
    pa = ROUNDDOWN(pa, PGSIZE);
    for (; n > 0; n--, la += PGSIZE, pa += PGSIZE)
    {
        pte_t *ptep = get_pte(pgdir, la, 1);
        assert(ptep != NULL);
        *ptep = pte_create(pa >> PGSHIFT, PTE_V | perm);
    }
}

// boot_alloc_page - allocate one page using pmm->alloc_pages(1)
// return value: the kernel virtual address of this allocated page
// note: this function is used to get the memory for PDT(Page Directory
// Table)&PT(Page Table)
static void *boot_alloc_page(void)
{
    struct Page *p = alloc_page();
    if (p == NULL)
    {
        panic("boot_alloc_page failed.\n");
    }
    return page2kva(p);
}

// pmm_init - setup a pmm to manage physical memory, build PDT&PT to setup
// paging mechanism
//         - check the correctness of pmm & paging mechanism, print PDT&PT
void pmm_init(void)
{
    // We need to alloc/free the physical memory (granularity is 4KB or other
    // size).
    // So a framework of physical memory manager (struct pmm_manager)is defined
    // in pmm.h
    // First we should init a physical memory manager(pmm) based on the
    // framework.
    // Then pmm can alloc/free the physical memory.
    // Now the first_fit/best_fit/worst_fit/buddy_system pmm are available.
    init_pmm_manager();

    // detect physical memory space, reserve already used memory,
    // then use pmm->init_memmap to create free page list
    page_init();

    // use pmm->check to verify the correctness of the alloc/free function in a
    // pmm
    check_alloc_page();

    // create boot_pgdir, an initial page directory(Page Directory Table, PDT)
    extern char boot_page_table_sv39[];
    boot_pgdir_va = (pte_t *)boot_page_table_sv39;
    boot_pgdir_pa = PADDR(boot_pgdir_va);

    check_pgdir();

    static_assert(KERNBASE % PTSIZE == 0 && KERNTOP % PTSIZE == 0);

    // now the basic virtual memory map(see memalyout.h) is established.
    // check the correctness of the basic virtual memory map.
    check_boot_pgdir();

    kmalloc_init();
}

// get_pte - get pte and return the kernel virtual address of this pte for la
//        - if the PT contians this pte didn't exist, alloc a page for PT
// parameter:
//  pgdir:  the kernel virtual base address of PDT
//  la:     the linear address need to map
//  create: a logical value to decide if alloc a page for PT
// return vaule: the kernel virtual address of this pte
pte_t *get_pte(pde_t *pgdir, uintptr_t la, bool create)
{
    pde_t *pdep1 = &pgdir[PDX1(la)];
    if (!(*pdep1 & PTE_V))
    {
        struct Page *page;
        if (!create || (page = alloc_page()) == NULL)
        {
            return NULL;
        }
        set_page_ref(page, 1);
        uintptr_t pa = page2pa(page);
        memset(KADDR(pa), 0, PGSIZE);
        *pdep1 = pte_create(page2ppn(page), PTE_U | PTE_V);
    }

    pde_t *pdep0 = &((pde_t *)KADDR(PDE_ADDR(*pdep1)))[PDX0(la)];
    if (!(*pdep0 & PTE_V))
    {
#ifdef LAB5_COW_TEST
        if (create && cow_test_fail_leaf_table(pgdir, la))
        {
            return NULL;
        }
#endif
        struct Page *page;
        if (!create || (page = alloc_page()) == NULL)
        {
            return NULL;
        }
        set_page_ref(page, 1);
        uintptr_t pa = page2pa(page);
        memset(KADDR(pa), 0, PGSIZE);
        *pdep0 = pte_create(page2ppn(page), PTE_U | PTE_V);
    }
    return &((pte_t *)KADDR(PDE_ADDR(*pdep0)))[PTX(la)];
}

// get_page - get related Page struct for linear address la using PDT pgdir
struct Page *get_page(pde_t *pgdir, uintptr_t la, pte_t **ptep_store)
{
    pte_t *ptep = get_pte(pgdir, la, 0);
    if (ptep_store != NULL)
    {
        *ptep_store = ptep;
    }
    if (ptep != NULL && *ptep & PTE_V)
    {
        return pte2page(*ptep);
    }
    return NULL;
}

// page_remove_pte - free an Page sturct which is related linear address la
//                - and clean(invalidate) pte which is related linear address la
// note: PT is changed, so the TLB need to be invalidate
static inline void page_remove_pte(pde_t *pgdir, uintptr_t la, pte_t *ptep)
{
    if (*ptep & PTE_V)
    {
        struct Page *page = pte2page(*ptep);
        page_ref_dec(page);
        if (page_ref(page) == 0)
        {
            free_page(page);
        }
        *ptep = 0;
        tlb_invalidate(pgdir, la);
    }
}

void unmap_range(pde_t *pgdir, uintptr_t start, uintptr_t end)
{
    assert(start % PGSIZE == 0 && end % PGSIZE == 0);
    assert(USER_ACCESS(start, end));

    do
    {
        pte_t *ptep = get_pte(pgdir, start, 0);
        if (ptep == NULL)
        {
            start = ROUNDDOWN(start + PTSIZE, PTSIZE);
            continue;
        }
        if (*ptep != 0)
        {
            page_remove_pte(pgdir, start, ptep);
        }
        start += PGSIZE;
    } while (start != 0 && start < end);
}

void exit_range(pde_t *pgdir, uintptr_t start, uintptr_t end)
{
    assert(start % PGSIZE == 0 && end % PGSIZE == 0);
    assert(USER_ACCESS(start, end));

    uintptr_t d1start, d0start;
    int free_pt, free_pd0;
    pde_t *pd0, *pt, pde1, pde0;
    d1start = ROUNDDOWN(start, PDSIZE);
    d0start = ROUNDDOWN(start, PTSIZE);
    do
    {
        // level 1 page directory entry
        pde1 = pgdir[PDX1(d1start)];
        // if there is a valid entry, get into level 0
        // and try to free all page tables pointed to by
        // all valid entries in level 0 page directory,
        // then try to free this level 0 page directory
        // and update level 1 entry
        if (pde1 & PTE_V)
        {
            pd0 = page2kva(pde2page(pde1));
            // try to free all page tables
            free_pd0 = 1;
            do
            {
                pde0 = pd0[PDX0(d0start)];
                if (pde0 & PTE_V)
                {
                    pt = page2kva(pde2page(pde0));
                    // try to free page table
                    free_pt = 1;
                    for (int i = 0; i < NPTEENTRY; i++)
                        if (pt[i] & PTE_V)
                        {
                            free_pt = 0;
                            break;
                        }
                    // free it only when all entry are already invalid
                    if (free_pt)
                    {
                        free_page(pde2page(pde0));
                        pd0[PDX0(d0start)] = 0;
                    }
                }
                else
                    free_pd0 = 0;
                d0start += PTSIZE;
            } while (d0start != 0 && d0start < d1start + PDSIZE && d0start < end);
            // free level 0 page directory only when all pde0s in it are already invalid
            if (free_pd0)
            {
                free_page(pde2page(pde1));
                pgdir[PDX1(d1start)] = 0;
            }
        }
        d1start += PDSIZE;
        d0start = d1start;
    } while (d1start != 0 && d1start < end);
}


//lab5 function3 2514039 

static int copy_user_range(pde_t *to, pde_t *from, uintptr_t start, uintptr_t end,
                           bool share, bool cow, bool writable)
{
    if (to == from || PGOFF(start) != 0 || PGOFF(end) != 0 ||
        start < USERBASE || start > end || end > USERTOP)
    {
        return -E_INVAL;
    }
    while (start < end)
    {
        pte_t *ptep = get_pte(from, start, 0);
        if (ptep == NULL)
        {
            // No leaf table in this 2 MiB region; resume at the next one.
            start = ROUNDDOWN(start, PTSIZE) + PTSIZE;
            continue;
        }
        pte_t pte = *ptep;
        if (pte & PTE_V)
        {
            if (!(pte & PTE_U) || !(pte & (PTE_R | PTE_X)) ||
                ((pte & PTE_W) && !(pte & PTE_R)))
            {
                return -E_INVAL;
            }
            struct Page *src = pte2page(pte);
            struct Page *dst = src;
            uint32_t perm = pte & (PTE_U | PTE_R | PTE_W | PTE_X | PTE_A | PTE_D);
            if (cow && (pte & (PTE_W | PTE_COW)))
            {
                if (!writable)
                {
                    return -E_INVAL;
                }
                perm = (perm & ~PTE_W) | PTE_COW;
            }
            if (!share)
            {
                dst = alloc_page();
                if (dst == NULL)
                {
                    return -E_NO_MEM;
                }
                memcpy(page2kva(dst), page2kva(src), PGSIZE);
            }
            // Explicit sharing uses the same page and an additional mapping ref.
            int ret = page_insert(to, dst, start, perm);
            if (ret != 0)
            {
                if (!share)
                {
                    free_page(dst);
                }
                return ret;
            }
            // As with ELF loading, clear the reserved U bit on Sv39 non-leaves.
            pde_t *root = &to[PDX1(start)];
            pde_t *middle = KADDR(PDE_ADDR(*root));
            *root &= ~PTE_U;
            middle[PDX0(start)] &= ~PTE_U;
            if (cow && (perm & PTE_COW))
            {
                if (pte & PTE_W)
                {
                    *ptep = (pte & ~PTE_W) | PTE_COW;
                    tlb_invalidate(from, start);
                }
#if defined(LAB5_COW) && defined(LAB5_COW_DIAG)
                pte_t child = *get_pte(to, start, 0);
                cprintf("cow fork pid=%d va=%lx parent=%lx child=%lx refs=%d\n",
                        current->pid, start, PTE_ADDR(*ptep), PTE_ADDR(child),
                        page_ref(src));
#endif
            }
        }
        start += PGSIZE;
    }
    return 0;
}

int copy_range(pde_t *to, pde_t *from, uintptr_t start, uintptr_t end, bool share)
{
    return copy_user_range(to, from, start, end, share, 0, 0);
}

#ifdef LAB5_COW
int copy_range_cow(pde_t *to, pde_t *from, uintptr_t start, uintptr_t end,
                   bool writable)
{
    return copy_user_range(to, from, start, end, 1, 1, writable);
}
#endif

//lab4 请补充你在lab4中的代码

int page_insert(pde_t *pgdir, struct Page *page, uintptr_t la, uint32_t perm)
{
    pte_t *ptep = get_pte(pgdir, la, 1);
    if (ptep == NULL)
    {
        // get_pte may retain an intermediate table allocated before failure.
        return -E_NO_MEM;
    }

    page_ref_inc(page);
    if (*ptep & PTE_V)
    {
        if (pte2page(*ptep) == page)
        {
            // Permission update: cancel the extra reference without freeing page.
            page_ref_dec(page);
        }
        else
        {
            page_remove_pte(pgdir, la, ptep);
        }
    }
    *ptep = pte_create(page2ppn(page), perm);
    tlb_invalidate(pgdir, la);
    return 0;
}

void page_remove(pde_t *pgdir, uintptr_t la)
{
    pte_t *ptep = get_pte(pgdir, la, 0);
    if (ptep != NULL)
    {
        page_remove_pte(pgdir, la, ptep);
    }
}


// invalidate a TLB entry, but only if the page tables being
// edited are the ones currently in use by the processor.
void tlb_invalidate(pde_t *pgdir, uintptr_t la)
{
    asm volatile("sfence.vma %0" : : "r"(la) : "memory");
}

// pgdir_alloc_page - call alloc_page & page_insert functions to
//                  - allocate a page size memory & setup an addr map
//                  - pa<->la with linear address la and the PDT pgdir
struct Page *pgdir_alloc_page(pde_t *pgdir, uintptr_t la, uint32_t perm)
{
    struct Page *page = alloc_page();
    if (page != NULL)
    {
        if (page_insert(pgdir, page, la, perm) != 0)
        {
            free_page(page);
            return NULL;
        }
        // swap_map_swappable(check_mm_struct, la, page, 0);
        page->pra_vaddr = la;
        assert(page_ref(page) == 1);
        // cprintf("get No. %d  page: pra_vaddr %x, pra_link.prev %x,
        // pra_link_next %x in pgdir_alloc_page\n", (page-pages),
        // page->pra_vaddr,page->pra_page_link.prev,
        // page->pra_page_link.next);
    }

    return page;
}

static void check_alloc_page(void)
{
    pmm_manager->check();
    cprintf("check_alloc_page() succeeded!\n");
}

static void check_pgdir(void)
{
    // assert(npage <= KMEMSIZE / PGSIZE);
    // The memory starts at 2GB in RISC-V
    // so npage is always larger than KMEMSIZE / PGSIZE
    size_t nr_free_store;

    nr_free_store = nr_free_pages();

    assert(npage <= KERNTOP / PGSIZE);
    assert(boot_pgdir_va != NULL && (uint32_t)PGOFF(boot_pgdir_va) == 0);
    assert(get_page(boot_pgdir_va, 0x0, NULL) == NULL);

    struct Page *p1, *p2;
    p1 = alloc_page();
    assert(page_insert(boot_pgdir_va, p1, 0x0, 0) == 0);

    pte_t *ptep;
    assert((ptep = get_pte(boot_pgdir_va, 0x0, 0)) != NULL);
    assert(pte2page(*ptep) == p1);
    assert(page_ref(p1) == 1);

    ptep = (pte_t *)KADDR(PDE_ADDR(boot_pgdir_va[0]));
    ptep = (pte_t *)KADDR(PDE_ADDR(ptep[0])) + 1;
    assert(get_pte(boot_pgdir_va, PGSIZE, 0) == ptep);

    p2 = alloc_page();
    assert(page_insert(boot_pgdir_va, p2, PGSIZE, PTE_U | PTE_W) == 0);
    assert((ptep = get_pte(boot_pgdir_va, PGSIZE, 0)) != NULL);
    assert(*ptep & PTE_U);
    assert(*ptep & PTE_W);
    assert(boot_pgdir_va[0] & PTE_U);
    assert(page_ref(p2) == 1);

    assert(page_insert(boot_pgdir_va, p1, PGSIZE, 0) == 0);
    assert(page_ref(p1) == 2);
    assert(page_ref(p2) == 0);
    assert((ptep = get_pte(boot_pgdir_va, PGSIZE, 0)) != NULL);
    assert(pte2page(*ptep) == p1);
    assert((*ptep & PTE_U) == 0);

    page_remove(boot_pgdir_va, 0x0);
    assert(page_ref(p1) == 1);
    assert(page_ref(p2) == 0);

    page_remove(boot_pgdir_va, PGSIZE);
    assert(page_ref(p1) == 0);
    assert(page_ref(p2) == 0);

    assert(page_ref(pde2page(boot_pgdir_va[0])) == 1);

    pde_t *pd1 = boot_pgdir_va, *pd0 = page2kva(pde2page(boot_pgdir_va[0]));
    free_page(pde2page(pd0[0]));
    free_page(pde2page(pd1[0]));
    boot_pgdir_va[0] = 0;
    flush_tlb();

    assert(nr_free_store == nr_free_pages());

    cprintf("check_pgdir() succeeded!\n");
}

static void check_boot_pgdir(void)
{
    size_t nr_free_store;
    pte_t *ptep;
    int i;

    nr_free_store = nr_free_pages();

    for (i = ROUNDDOWN(KERNBASE, PGSIZE); i < npage * PGSIZE; i += PGSIZE)
    {
        assert((ptep = get_pte(boot_pgdir_va, (uintptr_t)KADDR(i), 0)) != NULL);
        assert(PTE_ADDR(*ptep) == i);
    }

    assert(boot_pgdir_va[0] == 0);

    struct Page *p;
    p = alloc_page();
    assert(page_insert(boot_pgdir_va, p, 0x100, PTE_W | PTE_R) == 0);
    assert(page_ref(p) == 1);
    assert(page_insert(boot_pgdir_va, p, 0x100 + PGSIZE, PTE_W | PTE_R) == 0);
    assert(page_ref(p) == 2);

    const char *str = "ucore: Hello world!!";
    strcpy((void *)0x100, str);
    assert(strcmp((void *)0x100, (void *)(0x100 + PGSIZE)) == 0);

    *(char *)(page2kva(p) + 0x100) = '\0';
    assert(strlen((const char *)0x100) == 0);

    pde_t *pd1 = boot_pgdir_va, *pd0 = page2kva(pde2page(boot_pgdir_va[0]));
    free_page(p);
    free_page(pde2page(pd0[0]));
    free_page(pde2page(pd1[0]));
    boot_pgdir_va[0] = 0;
    flush_tlb();

    assert(nr_free_store == nr_free_pages());

    cprintf("check_boot_pgdir() succeeded!\n");
}

// perm2str - use string 'u,r,w,-' to present the permission
static const char *perm2str(int perm)
{
    static char str[4];
    str[0] = (perm & PTE_U) ? 'u' : '-';
    str[1] = 'r';
    str[2] = (perm & PTE_W) ? 'w' : '-';
    str[3] = '\0';
    return str;
}

// get_pgtable_items - In [left, right] range of PDT or PT, find a continuous
// linear addr space
//                  - (left_store*X_SIZE~right_store*X_SIZE) for PDT or PT
//                  - X_SIZE=PTSIZE=4M, if PDT; X_SIZE=PGSIZE=4K, if PT
// paramemters:
//  left:        no use ???
//  right:       the high side of table's range
//  start:       the low side of table's range
//  table:       the beginning addr of table
//  left_store:  the pointer of the high side of table's next range
//  right_store: the pointer of the low side of table's next range
//  return value: 0 - not a invalid item range, perm - a valid item range with
//  perm permission
static int get_pgtable_items(size_t left, size_t right, size_t start,
                             uintptr_t *table, size_t *left_store,
                             size_t *right_store)
{
    if (start >= right)
    {
        return 0;
    }
    while (start < right && !(table[start] & PTE_V))
    {
        start++;
    }
    if (start < right)
    {
        if (left_store != NULL)
        {
            *left_store = start;
        }
        int perm = (table[start++] & PTE_USER);
        while (start < right && (table[start] & PTE_USER) == perm)
        {
            start++;
        }
        if (right_store != NULL)
        {
            *right_store = start;
        }
        return perm;
    }
    return 0;
}

static void print_sv39_leaves(const pte_t *table, uintptr_t va_base, int shift)
{
    for (size_t i = 0; i < NPTEENTRY; i++)
    {
        pte_t pte = table[i];
        if (!(pte & PTE_V))
        {
            continue;
        }

        uintptr_t va = va_base | ((uintptr_t)i << shift);
        if (shift == PDX1SHIFT && i >= NPDEENTRY / 2)
        {
            va |= ~(uintptr_t)0 << (PDX1SHIFT + 9);
        }
        uintptr_t pa = PTE_ADDR(pte);
        if (pte & (PTE_R | PTE_W | PTE_X))
        {
            uintptr_t size = (uintptr_t)1 << shift;
            if (((pte & PTE_W) && !(pte & PTE_R)) || pa % size != 0)
            {
                cprintf("  VA %016lx: invalid leaf PTE %016lx\n", va, pte);
                continue;
            }
            cprintf("  VA %016lx -> PA %016lx size %lu %c%c%c%c\n",
                    va, pa, size, (pte & PTE_U) ? 'u' : '-',
                    (pte & PTE_R) ? 'r' : '-', (pte & PTE_W) ? 'w' : '-',
                    (pte & PTE_X) ? 'x' : '-');
            continue;
        }

        // Only descend through table pages in the kernel direct map.
        if (shift == PTXSHIFT || PPN(pa) < nbase || PPN(pa) >= npage)
        {
            cprintf("  VA %016lx: cannot follow table PTE %016lx\n", va, pte);
            continue;
        }
        print_sv39_leaves(KADDR(pa), va, shift - (PDX0SHIFT - PTXSHIFT));
    }
}

void print_pgdir(void)
{
    const pte_t *root = boot_pgdir_va;
    const char *source = "boot";
    if (current != NULL && current->mm != NULL && current->mm->pgdir != NULL)
    {
        root = current->mm->pgdir;
        source = "current";
    }
    if (root == NULL)
    {
        cprintf("Sv39: no page table available\n");
        return;
    }

    cprintf("Sv39 %s page table: leaf mappings (VA, PA, size, urwx)\n", source);
    print_sv39_leaves(root, 0, PDX1SHIFT);
}
