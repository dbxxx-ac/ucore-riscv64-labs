#ifndef __KERN_MM_KMALLOC_H__
#define __KERN_MM_KMALLOC_H__

#include <defs.h>

#define KMALLOC_MAX_ORDER 10

void kmalloc_init(void);

void *kmalloc(size_t n);
void kfree(void *objp);

// Live kmalloc capacity, including small-block headers and rounding.
size_t kallocated(void);
// Physical pages retained by the small-object pool, including free blocks.
size_t kmalloc_pool_pages(void);

#endif /* !__KERN_MM_KMALLOC_H__ */
