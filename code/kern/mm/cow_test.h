#ifndef __KERN_MM_COW_TEST_H__
#define __KERN_MM_COW_TEST_H__

#ifdef LAB5_COW_TEST
#ifndef LAB5_COW
#error LAB5_COW_TEST requires LAB5_COW
#endif
#include <memlayout.h>

bool cow_test_fail_leaf_table(pde_t *pgdir, uintptr_t va);
bool cow_test_fail_write_alloc(uintptr_t va);
#endif

#endif
