#include <mmu.h>
#include <memlayout.h>

	.section .text,"ax",%progbits
	.globl kern_entry
kern_entry:
	# a0: hartid
	# a1: dtb physical address
	# save hartid and dtb address
	la t0, boot_hartid
	sd a0, 0(t0)
	la t0, boot_dtb
	sd a1, 0(t0)

	# t0 := 三级页表的虚拟地址
	lui     t0, %hi(boot_page_table_sv39)
	# t1 := 0xffffffff40000000 即虚实映射偏移量
	li      t1, 0xffffffffc0000000 - 0x80000000
	# t0 减去虚实映射偏移量 0xffffffff40000000，变为三级页表的物理地址
	sub     t0, t0, t1
	# t0 >>= 12，变为三级页表的物理页号
	srli    t0, t0, 12

	# t1 := 8 << 60，设置 satp 的 MODE 字段为 Sv39
	li      t1, 8 << 60
	# 将刚才计算出的预设三级页表物理页号附加到 satp 中
	or      t0, t0, t1
	# 切换页表时仍在低地址执行，先准备高地址的跳转目标。
	lui t2, %hi(.Lhigh_entry)
	addi t2, t2, %lo(.Lhigh_entry)
	csrw satp, t0
	jr t2

.Lhigh_entry:
	# 到达高地址后撤销临时低地址映射，并刷新 TLB。
	la t0, .Lidentity_pte
	sd zero, 0(t0)
	sfence.vma

	# 1. 使用临时寄存器 t1 计算栈顶的精确地址
	lui t1, %hi(bootstacktop)
	addi t1, t1, %lo(bootstacktop)
	# 2. 将精确地址一次性地、安全地传给 sp
	mv sp, t1
	# 现在栈指针已经完美设置，可以安全地调用任何C函数了
	# 然后跳转到 kern_init (不再返回)
	lui t0, %hi(kern_init)
	addi t0, t0, %lo(kern_init)
	jr t0

.section .data
	# .align 2^12
	.align PGSHIFT
	.global bootstack
bootstack:
	.space KSTACKSIZE
	.global bootstacktop
bootstacktop:

	# a page table for Sv39
	.align PGSHIFT
	.global boot_page_table_sv39
# 分配 4KiB 内存给预设的三级页表
boot_page_table_sv39:
	# 临时恒等映射 0x80000000 所在的 1 GiB，使用根页表第 2 项。
	.zero 8 * 2
.Lidentity_pte:
	.quad (0x80000 << 10) | 0xcf # VRWXAD
	# 高地址 0xffffffffc0000000 映射到同一物理空间，使用第 511 项。
	.zero 8 * (511 - 3)
	.quad (0x80000 << 10) | 0xcf # VRWXAD

	.global boot_hartid
boot_hartid:
	.quad 0
	.global boot_dtb
boot_dtb:
	.quad 0
