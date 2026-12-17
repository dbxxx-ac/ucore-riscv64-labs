## 2026-12-17 · Lab6 前序移植第一步

工作目录：`/home/student/oslab/lab6-work`。只读参考 Lab5 同名文件，源码仅修改 `kern/mm/default_pmm.c`。保留 lab2 标记、`basic_check()` 和 `default_check()`，未改 `page_init()`。定义 `free_area`，初始化链表和计数，按地址登记空闲块。管理器名称为 `default_pmm_manager`，检查回调为 `default_check`。

代码行为（未运行内核）：

- 恰好匹配时直接摘下整块，清除块首标记，扣减申请页数。
- 需要拆分时取最小合适块的前段，余段在原位置重新标记并入链；同大小优先低地址。
- 没有足够大的连续块时返回 `NULL`，链表和计数不变。
- 释放时按地址插入，先合并相邻左块，再合并相邻右块，清除被吸收块的块首标记，仅增加本次释放的页数。

使用 Lab6 Makefile 执行 `make -B obj/kern/mm/default_pmm.o`，退出状态 `0`，实际输出：

```text
+ cc kern/mm/default_pmm.c
```

执行 `nm -g --defined-only obj/kern/mm/default_pmm.o`，退出状态 `0`，实际输出：

```text
0000000000000000 R default_pmm_manager
0000000000000000 B free_area
```

本轮仅验证对象文件编译和符号导出，未验证完整内核启动日志或运行时自检。

## 2026-12-17 · Lab6 前序移植第二步

已确认目录 `/home/student/oslab/lab6-work`。只读参考 Lab5 的 `page_init()`，源码仅在 `kern/mm/pmm.c` 的 lab2 标记后补入该函数。保留 lab2、lab4、lab5 标记及内存和页表自检。

通过 `get_memory_base()`、`get_memory_size()` 读取设备树范围，要求起点为 `DRAM_BASE`（0x80000000）。将 RAM 末端限制在 `KERNTOP - PHYSICAL_MEMORY_OFFSET`（0x88000000）以内并按 4096 字节向下对齐。设置 `va_pa_offset` 后，按 `pages[PPN(pa) - nbase]` 的索引关系在内核映像后对齐放置 `npage - nbase` 个描述符。先全部标为保留，再将描述符之后的完整页通过 `init_memmap()` 交给 Best-Fit。保留无效范围、地址溢出、描述符空间不足及无完整空闲页的检查。

执行 `make -B obj/kern/mm/pmm.o`，退出状态 `0`，实际输出：

```text
+ cc kern/mm/pmm.c
```

独立编译确认该源文件能按 Lab6 配置生成对象文件，未链接或启动内核。实际设备树范围、描述符布局、空闲页计数及内存和页表自检需启动验证；异常分支需构造对应边界条件验证。

## 2026-12-17 · Lab6 前序移植第三步

源码仅修改 kern/mm/pmm.c。在 lab4 标记处移植 page_insert() 和 page_remove()，保留实验标记、page_init() 和自检。插入先取得页表项，失败返回 -E_NO_MEM 且不改变传入页引用；同页更新权限时抵消额外引用，异页替换及解除映射复用 page_remove_pte()。解除不存在的映射不创建页表。

另在 tlb_invalidate() 的 sfence.vma 内联汇编中补齐 memory 编译器屏障。

执行 make -B obj/kern/mm/pmm.o，退出状态 0，实际输出：

    + cc kern/mm/pmm.c

仅验证独立编译，未启动内核运行页表自检。

## 2026-12-17 · Lab6 前序移植第四步

源码仅在 kern/mm/pmm.c 的 lab5 标记处补齐 copy_range()，保留公开签名、实验标记和原有页表操作。核对 USERBASE=0x00200000、USERTOP=0x80000000、PGSIZE=4096、PTSIZE=2 MiB。

检查页表指针及对齐的用户区间，跳过未映射页。普通复制分配新页并复制内容，显式共享复用源页。通过 page_insert() 建立同址映射，保留用户叶权限，清除目标两级非叶 PTE_U。映射失败释放尚未映射的新数据页，已建映射由上层清理。

执行 make -B obj/kern/mm/pmm.o，退出状态 0，实际输出：

    + cc kern/mm/pmm.c

独立编译通过，未启动内核验证 fork 隔离、共享引用计数及失败清理。

## 2026-12-17 · Lab6 前序移植第五步

源码仅在 kern/mm/vmm.c 的 lab5 标记后补齐 dup_mmap()，保留标记和公开签名。锁定源地址空间后遍历 VMA，先用 mm_map() 复制区间及权限，再用 copy_range(..., 0) 复制已映射页。任一步失败即停止遍历，统一解锁后返回原错误码；全部成功返回 0。部分目标地址空间由调用者清理。

执行 make -B obj/kern/mm/vmm.o，退出状态 0，实际输出：

    + cc kern/mm/vmm.c

仅验证独立编译，尚未运行普通 fork 和失败路径测试。

## 2026-12-17 · Lab6 前序移植第六步

源码仅修改 kern/mm/pmm.c：引入 proc.h，补齐 print_pgdir() 和文件内部的 print_sv39_leaves()。优先使用当前进程页表，否则使用启动页表。只读遍历 Sv39 各级叶项（含大页），打印虚拟地址、物理地址、大小和 urwx 权限。跳过无效项，对非法叶项、末级非叶项及越界的下级页表地址打印诊断并停止该分支。原有页表操作和自检未改动。

执行 make -B obj/kern/mm/pmm.o，退出状态 0，实际输出：

    + cc kern/mm/pmm.c

独立编译通过。运行时打印效果待内核及 sys_pgdir() 接通后验证。

## 2026-12-17 · Lab6 前序移植第七步

对比 Lab5、Lab6 的分配、释放和中断保护后，仅修改 kern/mm/kmalloc.c 和 kern/mm/kmalloc.h。沿用 Lab5 的小块边界、大块阶数计算及请求大小检查。kallocated() 按小块实际单元容量（含头部和对齐）或大块整页容量统计，成功分配后增加，释放时等量扣回。失败或 kfree(NULL) 不改变活跃容量。kmalloc_pool_pages() 统计实际加入小对象池的物理页，小块归池不减少页数。分配、释放和读取沿用本地中断保护及原有锁宏。

执行 make -B obj/kern/mm/kmalloc.o，退出状态 0，实际输出：

    + cc kern/mm/kmalloc.c

独立编译通过。待 init_main() 接通后，在创建用户进程前和全部退出回收后比较 kallocated() 以及 nr_free_pages() + kmalloc_pool_pages()。两项都应恢复基线，避免将池扩容后保留的物理页误判为泄漏。本轮未运行该检查。

## 2026-12-17 · Lab6 前序移植第八步

源码仅在 kern/process/switch.S 的 lab4 标记后补入 switch_to，保留标记。RV64 的 REGBYTES 为 8。逐项核对 struct context 和反汇编，保存与恢复的字节偏移一致：

    ra  sp  s0  s1  s2  s3  s4  s5  s6  s7  s8  s9  s10 s11
     0   8  16  24  32  40  48  56  64  72  80  88   96 104

执行 make -B obj/kern/process/switch.o，退出状态 0，实际输出：

    + cc kern/process/switch.S

执行 riscv64-unknown-elf-objdump -t -d obj/kern/process/switch.o，退出状态 0。符号表显示 switch_to 是 .text 全局函数，节内偏移 0x2，长度 0x6a。函数体依次为以 a0 为基址的 14 条 sd、以 a1 为基址的 14 条 ld 和 ret。

切换发生在内核函数调用边界。sp 恢复内核栈，s0 至 s11 是 ABI 要求跨调用保留的寄存器。ra 虽属调用者保存寄存器，但在此记录续执行地址，ret 用恢复后的 ra 转到目标进程的续执行位置。其他调用者保存寄存器由调用方按需保存，用户态现场另由陷阱帧维护。本轮未运行内核调度测试。

## 2026-12-17 · Lab6 前序移植第九步

源码仅修改 kern/trap/trapentry.S 两处实验标记后的代码，保留标记、SAVE_ALL、__trapret 和 forkrets。__alltraps 将陷阱帧指针传给 trap。RESTORE_ALL 入口显式关闭 SIE，写回 sstatus 时屏蔽 SIE，保留 SPIE 供 sret 恢复中断使能。按 SPP 设置 sscratch：返回 U 态写入帧基址加 288 字节，返回 S 态写零。

执行 make -B obj/kern/trap/trapentry.o，退出状态 0，实际输出：

    + cc kern/trap/trapentry.S

执行 riscv64-unknown-elf-objdump -dr obj/kern/trap/trapentry.o，退出状态 0。反汇编确认 0x6c 为 mv a0,sp，0x6e 有 R_RISCV_CALL trap 重定位，0x72 为 jalr。__trapret 从偏移 256、264 读取 status、epc，恢复通用寄存器后在 0xd8 执行 ld sp,16(sp)，0xda 执行 sret。forkrets 在 0xe0 跳回 __trapret。未启动内核验证运行时陷阱返回。

## 2026-12-17 · Lab6 移植第十步

仅在 kern/trap/trap.c 的两个实验标记后补入 interrupt_handler() 和 exception_handler()，保留标记、trap_dispatch()、trap()、print_ticks() 和 TICK_NUM。

S 态时钟中断预约下一事件并递增 ticks，current 有效时每 tick 调用 sched_class_proc_tick(current)，每 100 tick 调用 print_ticks()。时间片和重调度标志交由调度层处理，仍由 trap() 在返回用户态前检查是否调用 schedule()。其他中断和内核异常打印现场并 panic。用户 ecall 先将 epc 加 4 再调用 syscall()，其他用户异常打印现场并终止进程。未引入 COW。

执行 make -B obj/kern/trap/trap.o，退出状态 0，实际输出：

    + cc kern/trap/trap.c

仅完成独立编译，未运行内核或评分。调度、异常处理及 DEBUG_GRADE 退出时机待运行验证。

## 2026-12-17 · Lab6 前序移植第十一步

源码仅修改 kern/syscall/syscall.c 和 user/libs/syscall.c。保留 Lab6 调用号、分发表和用户函数签名。内核从当前陷阱帧的 a0 读取编号，a1 至 a5 读取参数，结果写回 a0；越界和空表项返回 -E_INVAL。保留普通 fork、wait、exec 参数语义，sys_pgdir 调用 print_pgdir()。用户封装改用显式 uintptr_t 参数和 RV64 固定寄存器，未用参数置零。

执行 make -B obj/kern/syscall/syscall.o obj/user/libs/syscall.o，命令退出状态 0，实际输出：

    + cc kern/syscall/syscall.c
    + cc user/libs/syscall.c

通过源码和 riscv64-unknown-elf-objdump -d obj/user/libs/syscall.o 核对：wait 的状态指针经 a2 传递；gettime 调用号 17，内核沿用 ticks × 10 毫秒；set_priority 调用号 255，优先级经 a1 传入，内核按原有 uint32_t 接口处理。未启动内核运行 priority 测试。

## 2026-12-17 · Lab6 第十二步

源码仅在 kern/process/proc.c 的 lab6 function1-1 标记后补入 alloc_proc()，保留标记。分配失败返回 NULL；成功后清零 PCB，设置 PROC_UNINIT、pid = -1 和启动页表物理地址，初始化进程及哈希链表节点。rq 为 NULL，使用 list_init() 和 skew_heap_init() 初始化 run_link 和 lab6_run_pool，time_slice 和 lab6_stride 为 0，lab6_priority 为 1。新 PCB 未入队。

执行 make -B obj/kern/process/proc.o，退出状态 0，实际输出：

    + cc kern/process/proc.c

其他待填代码未阻塞本次对象文件编译。未运行内核调度测试。

## 2026-12-17 · Lab6 第十三步

仅在 kern/process/proc.c 补入 activate_pgdir()、proc_run() 和 copy_thread()。保留公开签名、alloc_proc()、forkret() 及现有头文件。目标为 current 时不切换；否则保存并关闭本地中断，更新 current，通过 lsatp() 写入目标页表根并执行 sfence.vma，再调用 switch_to()。原执行流恢复后还原中断状态。

copy_thread() 在新进程 8192 字节内核栈顶部下方放置 288 字节陷阱帧，保持 16 字节对齐。子进程 a0 为 0，返回内核态时恢复内核栈顶，返回用户态时恢复传入的栈指针。context.ra 指向 forkret，context.sp 指向新陷阱帧，沿用 forkrets 返回路径。

执行 make -B obj/kern/process/proc.o，退出状态 0，实际输出：

    + cc kern/process/proc.c

独立编译和帧大小、对齐及容量静态断言通过，未运行内核验证进程切换和首次返回。

## 2026-12-17 · Lab6 第十四步

仅在 kern/process/proc.c 补入 kernel_thread()、destroy_user_mm()、copy_mm() 和 do_fork()。内核线程通过 s0、s1 传递函数和参数，设置内核返回状态并带 CLONE_VM 创建。地址空间支持启动页表、共享引用及独立复制。资源就绪后关本地中断复查进程上限，再分配 PID、登记哈希及父子关系并唤醒。失败时按已取得的资源回滚，共享 mm 仅在最后一个引用释放后销毁；清理部分用户映射和中间页表时跳过启动页表共享项。

执行 make -B obj/kern/process/proc.o。首次退出状态 2，实际输出：

    + cc kern/process/proc.c
    kern/process/proc.c: Assembler messages:
    kern/process/proc.c:391: Error: unrecognized opcode `fence.root_index'
    make: *** [Makefile:162：obj/kern/process/proc.o] 错误 1

恢复重命名索引时误改的 fence.i 指令后，重新执行同一命令，退出状态 0，实际输出：

    + cc kern/process/proc.c

源码检查：核对 kernel_thread_entry、set_links 和 wakeup_proc 接口；忽略注释和循环索引命名后，四个函数与 Lab5 同名实现比对无差异。未运行内核或故障注入测试。

## 2026-12-17 · Lab6 第十五步

源码仅在 kern/process/proc.c 增加 do_exit()、do_wait()、do_yield()、do_kill() 和内部辅助函数 proc_buffer_ok()、wake_child_waiter()。沿用普通 fork 路径，不引入 COW。

退出时切回启动页表，按引用数释放用户地址空间，保存退出码并置为 PROC_ZOMBIE，唤醒等待的父进程，将子进程转交 initproc 后调度。等待时在本地中断保护下查找指定或任意子进程，登记 WT_CHILD 并睡眠。无匹配子进程返回 -E_BAD_PROC；退出码地址未通过区域或用户页映射校验时返回 -E_INVAL，保留僵尸供重试。写回成功或无需写回时摘除登记并释放内核栈和 PCB。让出设置 need_resched；终止设置 PF_EXITING，对 WT_INTERRUPTED 标记的睡眠进程调用 wakeup_proc()。

执行 make -B obj/kern/process/proc.o，退出状态 0，实际输出：

    + cc kern/process/proc.c

使用 riscv64-unknown-elf-nm 检查 proc.o，四个公开函数均为 T 符号，schedule 和 wakeup_proc 为外部引用。kern/schedule/sched.c 中 schedule() 仍待补齐。本轮未链接或运行内核。

## 2026-12-17 · Lab6 第十六步

仅在 kern/process/proc.c 补入 alloc_image_page()、load_segment()、load_icode()、do_execve()、kernel_execve() 和装载限制常量。保留 do_execve() 公开签名及原有 KERNEL_EXECVE 宏。

校验 ELF64 RISC-V 可执行文件、程序头、段边界和入口，在新地址空间按权限映射，先清零整页再复制文件数据，清除两级非叶 PTE_U，用户栈底页不映射。失败时销毁部分新映像，成功后才切换页表并按引用计数释放旧地址空间。设置用户入口、栈顶和返回状态。kernel_execve() 失败时恢复原陷阱帧指针及中断状态，成功时以汇编逆向复制陷阱帧到内核栈顶下方，直接跳转 forkrets。

执行 make -B obj/kern/process/proc.o，退出状态 0，实际输出：

    + cc kern/process/proc.c

忽略注释和循环索引命名后，五个函数与 Lab5 参考实现比对一致。riscv64-unknown-elf-nm 确认 proc.o 导出 do_execve。尚未接入调用者，静态 kernel_execve 未生成独立符号；首次返回用户态的汇编交接只做了源码核对。未运行内核验证装载、失败回滚或用户态返回。

## 2026-12-17 · Lab6 第十七步

仅在 kern/process/proc.c 补入 user_main()、init_main()、proc_init() 和 cpu_idle()。保留原 ELF 装载和 Trap 返回实现。初始化进程链表和 PID 哈希表，用 bootstack 建立 PID 0 的 idle 并设为 current，再创建 PID 1 的 init。idle 在 need_resched 时调用 schedule()。用户程序默认选 hello，定义 TEST 时用 KERNEL_EXECVE2 装载指定程序。

init 等待并回收子进程后，检查仅余两个进程、无子进程、kallocated() 和 nr_free_pages() + kmalloc_pool_pages() 均恢复基线。全部满足才打印 init check memory pass.，之后继续等待并回收被接管的子进程。

按顺序执行以下编译命令，每次使用 riscv64-unknown-elf-nm -u obj/kern/process/proc.o 检查用户程序符号：

1. 默认配置，退出状态 0：

       make -B obj/kern/process/proc.o
       + cc kern/process/proc.c

   nm 检查结果：

       U _binary_obj___user_hello_out_size
       U _binary_obj___user_hello_out_start

2. priority 配置，退出状态 0：

       make -B obj/kern/process/proc.o "DEFS+=-DTEST=priority -DTESTSTART=_binary_obj___user_priority_out_start -DTESTSIZE=_binary_obj___user_priority_out_size"
       + cc kern/process/proc.c

   nm 检查结果：

       U _binary_obj___user_priority_out_size
       U _binary_obj___user_priority_out_start

3. 恢复默认配置，退出状态 0：

       make -B obj/kern/process/proc.o
       + cc kern/process/proc.c

   nm 检查结果：

       U _binary_obj___user_hello_out_size
       U _binary_obj___user_hello_out_start

最终 proc.o 为默认配置。仅验证编译及符号选择，未启动内核验证用户程序运行和内存回收。

## 2026-12-17 · Lab6 第十八步：默认 RR 调度与首次启动

源码仅修改 kern/schedule/sched.c 和 kern/schedule/default_sched.c，保留实验标记和现有框架。schedule() 在中断保护下清除调度请求，使用原封装重新入队、选择和出队，空队列回退 idleproc，更新 runs 并按需调用 proc_run()。RR_scheduler 实现五个回调，队尾入队、队首选择，维护节点、队列归属和计数，保留有效时间片，耗尽后请求重调度。核对了 tools/test_lab6.c 的 RR 断言，未单独执行该测试；未找到本地 Lab6 指导书，按提示中的模块二要求实现。

### 完整构建

执行 make，退出状态 0。user/testbss.c:29 的数组越界警告未阻止构建。实际输出：

~~~text
+ cc kern/init/entry.S
+ cc kern/init/init.c
+ cc kern/libs/stdio.c
+ cc kern/libs/readline.c
+ cc kern/debug/panic.c
+ cc kern/debug/kdebug.c
+ cc kern/debug/kmonitor.c
+ cc kern/driver/dtb.c
+ cc kern/driver/clock.c
+ cc kern/driver/console.c
+ cc kern/driver/picirq.c
+ cc kern/driver/intr.c
+ cc kern/mm/pmm.c
+ cc kern/mm/vmm.c
+ cc kern/process/entry.S
+ cc kern/schedule/sched.c
+ cc kern/schedule/default_sched_stride.c
+ cc kern/schedule/default_sched.c
+ cc libs/string.c
+ cc libs/printfmt.c
+ cc libs/hash.c
+ cc libs/rand.c
+ cc user/badarg.c
+ cc user/libs/panic.c
+ cc user/libs/ulib.c
+ cc user/libs/initcode.S
+ cc user/libs/stdio.c
+ cc user/libs/umain.c
+ cc user/forktree.c
+ cc user/faultread.c
+ cc user/divzero.c
+ cc user/exit.c
+ cc user/priority.c
+ cc user/hello.c
+ cc user/waitkill.c
+ cc user/softint.c
+ cc user/spin.c
+ cc user/yield.c
+ cc user/badsegment.c
+ cc user/testbss.c
user/testbss.c: In function 'main':
user/testbss.c:29:13: warning: array subscript 1049600 is above array bounds of 'uint32_t[1048576]' {aka 'unsigned int[1048576]'} [-Warray-bounds]
   29 |     bigarray[ARRAYSIZE + 1024] = 0;
      |     ~~~~~~~~^~~~~~~~~~~~~~~~~~
user/testbss.c:6:10: note: while referencing 'bigarray'
    6 | uint32_t bigarray[ARRAYSIZE];
      |          ^~~~~~~~
+ cc user/faultreadkernel.c
+ cc user/forktest.c
+ cc user/pgdir.c
+ cc user/matrix.c
+ ld bin/kernel
riscv64-unknown-elf-objcopy bin/kernel --strip-all -O binary bin/ucore.img
~~~

### 默认 hello 启动

执行 timeout -k 2s 20s make qemu，退出状态 124。启动验证通过：出现 sched class: RR_scheduler、hello pass. 和 init check memory pass.。活跃容量 704 字节、池页数 2、空闲页数 31532，回收前后均一致。随后内核继续打印时钟日志，20 秒后 timeout 发送 SIGTERM 停止空闲中的 QEMU，并非启动失败。串口及停止日志：

~~~text

OpenSBI v0.4 (Jul  2 2019 11:53:53)
   ____                    _____ ____ _____
  / __ \                  / ____|  _ \_   _|
 | |  | |_ __   ___ _ __ | (___ | |_) || |
 | |  | | '_ \ / _ \ '_ \ \___ \|  _ < | |
 | |__| | |_) |  __/ | | |____) | |_) || |_
  \____/| .__/ \___|_| |_|_____/|____/_____|
        | |
        |_|

Platform Name          : QEMU Virt Machine
Platform HART Features : RV64ACDFIMSU
Platform Max HARTs     : 8
Current Hart           : 0
Firmware Base          : 0x80000000
Firmware Size          : 112 KB
Runtime SBI Version    : 0.1

PMP0: 0x0000000080000000-0x000000008001ffff (A)
PMP1: 0x0000000000000000-0xffffffffffffffff (A,R,W,X)
(THU.CST) os is loading ...

Special kernel symbols:
  entry  0xc020004a (virtual)
  etext  0xc0205ae8 (virtual)
  edata  0xc02cb6d0 (virtual)
  end    0xc02cfbc0 (virtual)
Kernel executable memory footprint: 831KB
DTB Init
HartID: 0
DTB Address: 0x82200000
Physical Memory from DTB:
  Base: 0x0000000080000000
  Size: 0x0000000008000000 (128 MB)
  End:  0x0000000087ffffff
DTB init completed
memory management: default_pmm_manager
page_init: detected RAM [0x0000000080000000, 0x0000000088000000)
page_init: managed end 0x0000000088000000, npage 557056, descriptors 32768
page_init: descriptors VA 0xffffffffc02d0000, PA [0x00000000802d0000, 0x00000000804d0000)
page_init: free RAM [0x00000000804d0000, 0x0000000088000000), 31536 pages
check_alloc_page() succeeded!
check_pgdir() succeeded!
check_boot_pgdir() succeeded!
use SLOB allocator
kmalloc_init() succeeded!
check_vma_struct() succeeded!
check_vmm() succeeded.
sched class: RR_scheduler
++ setup timer interrupts
kernel_execve: pid = 2, name = "hello".
Hello world!!.
I am process 2.
hello pass.
all user-mode processes have quit.
init resources: live bytes 704 -> 704, pool pages 2 -> 2, free pages 31532 -> 31532
init check memory pass.
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
qemu-system-riscv64: terminating on signal 15 from pid 2 (timeout)
~~~

## 2026-12-17 · Lab6 第十九步：RR 的 priority 多进程基线

工作目录 /home/student/oslab/lab6-work。仅追加两份报告，未编辑源码。指定的 /home/student/oslab/Lab6-guide.md 不存在，未能核对指导书模块二原文。已查看 user/priority.c 和调度类选择代码，并通过串口确认 RR_scheduler 装载 priority（PID 2）。

### 本次结果

按创建顺序排列；时间取自各子进程的打印，单位为毫秒。

| PID | 优先级 | acc | 时间 |
| ---: | ---: | ---: | ---: |
| 3 | 1 | 724000 | 2010 |
| 4 | 2 | 748000 | 2020 |
| 5 | 3 | 720000 | 2020 |
| 6 | 4 | 708000 | 2030 |
| 7 | 5 | 660000 | 2010 |

五个子进程运行同一循环，每 4000 次检查一次系统时间，超过 2000 毫秒即退出。acc 均值为 712000，最大值约为最小值的 1.13 倍，计数接近但不完全相等，未随优先级递增。父进程按首个子进程的计数归一化并取整，得到 sched result: 1 1 1 1 1。对比 Stride 时应同时查看原始计数和比值。

父进程回收的五个退出码与子进程报告的 acc 一致。出现 init check memory pass. 后内核继续空闲，20 秒时 timeout 发送 SIGTERM，状态 124 不代表测试失败。恢复后 proc.o 引用 hello，bin/ucore.img 和 kern/process/proc.c 的 SHA-256 均与测试前一致。

### 命令、输出及退出状态

~~~text
$ sha256sum kern/process/proc.c bin/ucore.img
52895627fde8f3b8c7dc60f9d6adbc1459d434fb159c2fdb2f9a5e42a1f84957  kern/process/proc.c
3c3ee3d3c355d4a17839dbfc74187fe1bdf883462c8f04d0443f9e639b5f29a8  bin/ucore.img
退出状态：0
~~~

~~~text
$ make build-priority
+ cc kern/process/proc.c
+ ld bin/kernel
退出状态：0
~~~

~~~text
$ timeout -k 2s 20s qemu-system-riscv64 -machine virt -nographic -bios default -device loader,file=bin/ucore.img,addr=0x80200000

OpenSBI v0.4 (Jul  2 2019 11:53:53)
   ____                    _____ ____ _____
  / __ \                  / ____|  _ \_   _|
 | |  | |_ __   ___ _ __ | (___ | |_) || |
 | |  | | '_ \ / _ \ '_ \ \___ \|  _ < | |
 | |__| | |_) |  __/ | | |____) | |_) || |_
  \____/| .__/ \___|_| |_|_____/|____/_____|
        | |
        |_|

Platform Name          : QEMU Virt Machine
Platform HART Features : RV64ACDFIMSU
Platform Max HARTs     : 8
Current Hart           : 0
Firmware Base          : 0x80000000
Firmware Size          : 112 KB
Runtime SBI Version    : 0.1

PMP0: 0x0000000080000000-0x000000008001ffff (A)
PMP1: 0x0000000000000000-0xffffffffffffffff (A,R,W,X)
(THU.CST) os is loading ...

Special kernel symbols:
  entry  0xc020004a (virtual)
  etext  0xc0205ae8 (virtual)
  edata  0xc02cb6d0 (virtual)
  end    0xc02cfbc0 (virtual)
Kernel executable memory footprint: 831KB
DTB Init
HartID: 0
DTB Address: 0x82200000
Physical Memory from DTB:
  Base: 0x0000000080000000
  Size: 0x0000000008000000 (128 MB)
  End:  0x0000000087ffffff
DTB init completed
memory management: default_pmm_manager
page_init: detected RAM [0x0000000080000000, 0x0000000088000000)
page_init: managed end 0x0000000088000000, npage 557056, descriptors 32768
page_init: descriptors VA 0xffffffffc02d0000, PA [0x00000000802d0000, 0x00000000804d0000)
page_init: free RAM [0x00000000804d0000, 0x0000000088000000), 31536 pages
check_alloc_page() succeeded!
check_pgdir() succeeded!
check_boot_pgdir() succeeded!
use SLOB allocator
kmalloc_init() succeeded!
check_vma_struct() succeeded!
check_vmm() succeeded.
sched class: RR_scheduler
++ setup timer interrupts
kernel_execve: pid = 2, name = "priority".
set priority to 6
set priority to 1
set priority to 2
set priority to 3
set priority to 4
set priority to 5
main: fork ok,now need to wait pids.
100 ticks
100 ticks
child pid 7, acc 660000, time 2010
child pid 3, acc 724000, time 2010
child pid 4, acc 748000, time 2020
child pid 5, acc 720000, time 2020
child pid 6, acc 708000, time 2030
main: pid 3, acc 724000, time 2030
main: pid 4, acc 748000, time 2030
main: pid 5, acc 720000, time 2030
main: pid 6, acc 708000, time 2040
main: pid 7, acc 660000, time 2040
main: wait pids over
sched result: 1 1 1 1 1
all user-mode processes have quit.
init resources: live bytes 704 -> 704, pool pages 2 -> 2, free pages 31532 -> 31532
init check memory pass.
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
qemu-system-riscv64: terminating on signal 15 from pid 2 (timeout)
退出状态：124
~~~

~~~text
$ make -B obj/kern/process/proc.o
+ cc kern/process/proc.c
退出状态：0
~~~

~~~text
$ make
+ ld bin/kernel
riscv64-unknown-elf-objcopy bin/kernel --strip-all -O binary bin/ucore.img
退出状态：0
~~~

~~~text
$ sha256sum kern/process/proc.c bin/ucore.img
52895627fde8f3b8c7dc60f9d6adbc1459d434fb159c2fdb2f9a5e42a1f84957  kern/process/proc.c
3c3ee3d3c355d4a17839dbfc74187fe1bdf883462c8f04d0443f9e639b5f29a8  bin/ucore.img
退出状态：0
~~~

~~~text
$ riscv64-unknown-elf-nm -u obj/kern/process/proc.o | rg '_binary_obj___user_'
                 U _binary_obj___user_hello_out_size
                 U _binary_obj___user_hello_out_start
退出状态：0
~~~

## 2026-12-17 · Lab6 第二十步：Stride 调度器

仅在 kern/schedule/default_sched_stride.c 的 lab6 function3 标记后实现比较函数、五个回调及 stride_sched_class（stride_scheduler）。默认仍为 RR_scheduler。指定的 /home/student/oslab/Lab6-guide.md 不存在，未能核对原文；已核对 sched.h、proc.h、斜堆接口、调度调用点和官方断言。

斜堆出入队同步维护节点、堆根、rq 和 proc_num。空堆返回 NULL。pick_next 仅给最小值累加一次步长，依赖 schedule 紧接着 dequeue 该根并合并子堆。零优先级按 1 处理，整数除法商为零时步长取 1。保留有效剩余时间片，否则重置；耗尽时设置 need_resched。

比较器按 uint32_t 模减再转 int32_t，返回 -1、0、1。活跃进程的逻辑累计值须处于跨度严格小于 2^31 的区间，恰差半圈时方向不明确。每次仅给最小值增加 1 至 BIG_STRIDE（0x7fffffff），不会突破该界限。wakeup_proc 先将新建或唤醒的非当前进程设为 PROC_RUNNABLE，入队时将其对齐堆根；空堆时对齐非 idle 的当前进程，若也没有则首个进程建立基准。因此不会引入过时的睡眠值或初始零值。当前进程重新入队保留累计值。官方模拟 PCB 未设为运行态，保留测试预设值。

执行 make -B obj/kern/schedule/default_sched_stride.o，退出状态 0，实际输出：

    + cc kern/schedule/default_sched_stride.c

另用临时宿主机 GCC 程序运行 tools/test_lab6.c 的 test_lab6_stride_scheduler()，确认先选 PID 101、累计值增加、时间片耗尽请求调度、全部出队后堆空且计数为零。补测空堆、跨回绕比较、零和最大优先级、剩余时间片、当前进程重新入队和唤醒对齐。退出状态 0，实际输出：

    [Test Stride Scheduler] PASS
    Stride boundaries PASS

未切换内核调度类，未运行 Stride 的 QEMU 多进程测试。

## 2026-12-17 · Lab6 第二十一步：Stride 与 RR 的 priority 对比

只在 /tmp/lab6-stride.kEeZpi2N 切换调度类、构建并运行。主工程仅追加两份报告。串口确认 stride_scheduler 装载 priority（PID 2），五个子进程均被回收，init check memory pass.。此后 timeout 在 20 秒时发出 SIGTERM，退出状态 124，并非用户测试失败。

### 实测对比

RR 数据取自第十九步。按 user/priority.c 的 fork 顺序和父进程打印顺序配对，不按子进程退出先后配对。两组分别除以本组优先级 1 的 acc。偏差 = (Stride 比例 / 优先级 − 1) × 100%。

| 优先级 | PID | RR acc | RR 比例 | Stride acc | Stride 比例 | 相对理想比例偏差 |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 3 | 724000 | 1.000 | 264000 | 1.000 | 0.0% |
| 2 | 4 | 748000 | 1.033 | 528000 | 2.000 | 0.0% |
| 3 | 5 | 720000 | 0.994 | 688000 | 2.606 | -13.1% |
| 4 | 6 | 708000 | 0.978 | 836000 | 3.167 | -20.8% |
| 5 | 7 | 660000 | 0.912 | 1036000 | 3.924 | -21.5% |

RR 的 sched result 为 1 1 1 1 1；Stride 实测 1 2 3 3 4。Stride 下 acc 随优先级严格递增，优先级 5 约获得优先级 1 的 3.924 倍循环次数，低于理想的 5 倍。程序会对比值取整，故优先级 3 和 4 同显为 3，但原始计数并不相等。acc 只是同一循环负载下运行机会的近似量，单次有限窗口观测不能证明长期精确 CPU 份额。

### 主工程初始状态及干净副本

~~~text
$ pwd; find kern report -name AGENTS.md; ls /tmp/AGENTS.md 2>/dev/null; rg 'sched_class = &|\.name = "RR_scheduler"' kern/schedule/{sched,default_sched}.c; riscv64-unknown-elf-nm -u obj/kern/process/proc.o | rg '_binary_obj___user_'; sha256sum kern/schedule/sched.c bin/ucore.img
/home/student/oslab/lab6-work
kern/schedule/default_sched.c:    .name = "RR_scheduler",
kern/schedule/sched.c:    sched_class = &default_sched_class;
                 U _binary_obj___user_hello_out_size
                 U _binary_obj___user_hello_out_start
37f40e5e70abf3dc0c4c311c346c91c5defb101af1214c4d5166f8e012a61cfd  kern/schedule/sched.c
3c3ee3d3c355d4a17839dbfc74187fe1bdf883462c8f04d0443f9e639b5f29a8  bin/ucore.img
退出状态：0
~~~

~~~text
$ set -e; tempdir=$(mktemp -d /tmp/lab6-stride.XXXXXXXX); echo "$tempdir"; cp -R Makefile kern libs tools user "$tempdir/"; test ! -e "$tempdir/obj" && test ! -e "$tempdir/bin"
/tmp/lab6-stride.kEeZpi2N
退出状态：0
~~~

### 副本内切换、构建和完整串口输出

~~~text
$ apply_patch <<'PATCH'
*** Begin Patch
*** Update File: kern/schedule/sched.c
@@
-    sched_class = &default_sched_class;
+    sched_class = &stride_sched_class;
*** End Patch
PATCH
Exit code: 0
Wall time: 0.1 seconds
Output:
Success. Updated the following files:
M kern/schedule/sched.c
退出状态：0
~~~

~~~text
$ make build-priority
+ cc kern/init/entry.S
+ cc kern/init/init.c
+ cc kern/libs/stdio.c
+ cc kern/libs/readline.c
+ cc kern/debug/panic.c
+ cc kern/debug/kdebug.c
+ cc kern/debug/kmonitor.c
+ cc kern/driver/dtb.c
+ cc kern/driver/clock.c
+ cc kern/driver/console.c
+ cc kern/driver/picirq.c
+ cc kern/driver/intr.c
+ cc kern/trap/trap.c
+ cc kern/trap/trapentry.S
+ cc kern/mm/pmm.c
+ cc kern/mm/vmm.c
+ cc kern/mm/kmalloc.c
+ cc kern/mm/default_pmm.c
+ cc kern/process/entry.S
+ cc kern/process/switch.S
+ cc kern/process/proc.c
+ cc kern/schedule/sched.c
+ cc kern/schedule/default_sched_stride.c
+ cc kern/schedule/default_sched.c
+ cc kern/syscall/syscall.c
+ cc libs/string.c
+ cc libs/printfmt.c
+ cc libs/hash.c
+ cc libs/rand.c
+ cc user/badarg.c
+ cc user/libs/panic.c
+ cc user/libs/syscall.c
+ cc user/libs/ulib.c
+ cc user/libs/initcode.S
+ cc user/libs/stdio.c
+ cc user/libs/umain.c
+ cc user/forktree.c
+ cc user/faultread.c
+ cc user/divzero.c
+ cc user/exit.c
+ cc user/priority.c
+ cc user/hello.c
+ cc user/waitkill.c
+ cc user/softint.c
+ cc user/spin.c
+ cc user/yield.c
+ cc user/badsegment.c
+ cc user/testbss.c
user/testbss.c: In function 'main':
user/testbss.c:29:13: warning: array subscript 1049600 is above array bounds of 'uint32_t[1048576]' {aka 'unsigned int[1048576]'} [-Warray-bounds]
   29 |     bigarray[ARRAYSIZE + 1024] = 0;
      |     ~~~~~~~~^~~~~~~~~~~~~~~~~~
user/testbss.c:6:10: note: while referencing 'bigarray'
    6 | uint32_t bigarray[ARRAYSIZE];
      |          ^~~~~~~~
+ cc user/faultreadkernel.c
+ cc user/forktest.c
+ cc user/pgdir.c
+ cc user/matrix.c
+ ld bin/kernel
退出状态：0
~~~

~~~text
$ timeout -k 2s 20s qemu-system-riscv64 -machine virt -nographic -bios default -device loader,file=bin/ucore.img,addr=0x80200000

OpenSBI v0.4 (Jul  2 2019 11:53:53)
   ____                    _____ ____ _____
  / __ \                  / ____|  _ \_   _|
 | |  | |_ __   ___ _ __ | (___ | |_) || |
 | |  | | '_ \ / _ \ '_ \ \___ \|  _ < | |
 | |__| | |_) |  __/ | | |____) | |_) || |_
  \____/| .__/ \___|_| |_|_____/|____/_____|
        | |
        |_|

Platform Name          : QEMU Virt Machine
Platform HART Features : RV64ACDFIMSU
Platform Max HARTs     : 8
Current Hart           : 0
Firmware Base          : 0x80000000
Firmware Size          : 112 KB
Runtime SBI Version    : 0.1

PMP0: 0x0000000080000000-0x000000008001ffff (A)
PMP1: 0x0000000000000000-0xffffffffffffffff (A,R,W,X)
(THU.CST) os is loading ...

Special kernel symbols:
  entry  0xc020004a (virtual)
  etext  0xc0206064 (virtual)
  edata  0xc02cb688 (virtual)
  end    0xc02cfb78 (virtual)
Kernel executable memory footprint: 831KB
DTB Init
HartID: 0
DTB Address: 0x82200000
Physical Memory from DTB:
  Base: 0x0000000080000000
  Size: 0x0000000008000000 (128 MB)
  End:  0x0000000087ffffff
DTB init completed
memory management: default_pmm_manager
page_init: detected RAM [0x0000000080000000, 0x0000000088000000)
page_init: managed end 0x0000000088000000, npage 557056, descriptors 32768
page_init: descriptors VA 0xffffffffc02d0000, PA [0x00000000802d0000, 0x00000000804d0000)
page_init: free RAM [0x00000000804d0000, 0x0000000088000000), 31536 pages
check_alloc_page() succeeded!
check_pgdir() succeeded!
check_boot_pgdir() succeeded!
use SLOB allocator
kmalloc_init() succeeded!
check_vma_struct() succeeded!
check_vmm() succeeded.
sched class: stride_scheduler
++ setup timer interrupts
kernel_execve: pid = 2, name = "priority".
set priority to 6
main: fork ok,now need to wait pids.
set priority to 5
set priority to 4
set priority to 3
set priority to 2
set priority to 1
100 ticks
100 ticks
child pid 3, acc 264000, time 2010
main: pid 3, acc 264000, time 2020
child pid 7, acc 1036000, time 2020
child pid 6, acc 836000, time 2030
child pid 5, acc 688000, time 2030
child pid 4, acc 528000, time 2040
main: pid 4, acc 528000, time 2040
main: pid 5, acc 688000, time 2040
main: pid 6, acc 836000, time 2040
main: pid 7, acc 1036000, time 2050
main: wait pids over
sched result: 1 2 3 3 4
all user-mode processes have quit.
init resources: live bytes 704 -> 704, pool pages 2 -> 2, free pages 31532 -> 31532
init check memory pass.
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
100 ticks
qemu-system-riscv64: terminating on signal 15 from pid 2 (timeout)
退出状态：124
~~~

### 主工程复核

~~~text
$ pwd; find kern report -name AGENTS.md; ls /tmp/AGENTS.md 2>/dev/null; rg 'sched_class = &|\.name = "RR_scheduler"' kern/schedule/{sched,default_sched}.c; riscv64-unknown-elf-nm -u obj/kern/process/proc.o | rg '_binary_obj___user_'; sha256sum kern/schedule/sched.c bin/ucore.img
/home/student/oslab/lab6-work
kern/schedule/default_sched.c:    .name = "RR_scheduler",
kern/schedule/sched.c:    sched_class = &default_sched_class;
                 U _binary_obj___user_hello_out_size
                 U _binary_obj___user_hello_out_start
37f40e5e70abf3dc0c4c311c346c91c5defb101af1214c4d5166f8e012a61cfd  kern/schedule/sched.c
3c3ee3d3c355d4a17839dbfc74187fe1bdf883462c8f04d0443f9e639b5f29a8  bin/ucore.img
退出状态：0
~~~

主工程 sched.c 与 bin/ucore.img 的 SHA-256 均未改变。默认类仍是 RR_scheduler，proc.o 仍引用 hello 的起始和大小符号，镜像与先前验证的默认 hello 镜像一致。

## 2026-12-17 · Lab6 第二十二步：官方 make grade 基线

主机 oslabubuntu，主工程 /home/student/oslab/lab6-work。主机 ss -ltnp 'sport = :1234' 仅显示表头，评分前无监听。SiFive riscv64-unknown-elf-gcc 10.2.0、riscv64-unknown-elf-gdb 10.1、QEMU 4.1.1，make、python3 和 bc 可用。指导书缺失，依据 Makefile、tools/grade.sh 和 tools/inject.py 核对。仅执行一次官方评分，无修复或提交。

| 评分项 | 实际结果 | 分数 |
|---|---|---:|
| RR 断言 | PASS | 10/10 |
| Stride 断言 | PASS | 10/10 |
| priority 用户程序 | 已启动并 fork，未完成退出与回收 | 0/30 |
| 启动自检 | OK | 10/10 |
| 总分 | 评分脚本 1，make/timeout 2，非超时 | 30/60 |

### 实际步骤与原始日志

复制构建所需源码、配置和原版工具，不带历史构建产物。工作副本 /tmp/lab6-official.EKzly1OI/src，独立注入目录 /tmp/lab6-injected.hrtZoewY。Makefile 的 grade 目标清理副本并打包至外部目录，注入器复制两份测试文件、添加测试编译路径，在 sched_init() 末尾依次调用 RR 和 Stride 测试；实际调度仍为 RR。以下后台任务只在副本外备份日志，不修改评分输入。

~~~bash
cd /home/student/oslab/lab6-work
root=$(mktemp -d /tmp/lab6-official.XXXXXXXX)
grade=$(mktemp -d /tmp/lab6-injected.XXXXXXXX)
mkdir "$root/src"
cp -a Makefile CMakeLists.txt kern libs tools user "$root/src/"
cd "$root/src"
grade=/tmp/lab6-injected.hrtZoewY
(while [ ! -f ../grade.status ]; do
    if [ -s "$grade/.qemu.out" ]; then cp "$grade/.qemu.out" ../serial.log 2>/dev/null; fi
    if [ -s "$grade/.gdb.in" ]; then cp "$grade/.gdb.in" ../gdb.in 2>/dev/null; fi
    sleep 0.1
done) &
watcher=$!
timeout -k 5s 120s make grade GRADE_TMP="$grade" 2>&1 | tee ../grade.log
status=${PIPESTATUS[0]}
printf '%s\n' "$status" > ../grade.status
wait "$watcher"
if [ -f "$grade/.qemu.out" ]; then cp "$grade/.qemu.out" ../serial.log; fi
exit "$status"
~~~

原始文件：/tmp/lab6-official.EKzly1OI/grade.log、/tmp/lab6-official.EKzly1OI/grade.status、/tmp/lab6-official.EKzly1OI/serial.log、/tmp/lab6-official.EKzly1OI/gdb.in。串口备份与 /tmp/lab6-injected.hrtZoewY/.priority.log 经 cmp 比较一致（0）。临时文件可能被系统清理，以下保留完整文本。

### 官方评分输出

~~~text
lab6 injection complete
priority:                (2.2s)
  -check result:                               -RR Scheduler:                             OK
  -Stride Scheduler:                         OK
WRONG
   -e !! error: missing 'all user-mode processes have quit.'
   !! error: missing 'init check memory pass.'

  -check output:                             OK
Total Score: 30/60
make: *** [Makefile:272：grade] 错误 1
~~~

### 首个失败点

注入、构建、两项断言和启动检查均成功。priority 的首个缺失项是 all user-mode processes have quit.，随后缺少 init check memory pass.。没有证据表明内存回收本身失败：程序还未运行到该阶段。

串口显示首次 100 ticks 后立即 End of Test. 和 kern/trap/trap.c:27 的 EOT panic。发现提前结束后，在注入目录用 make -n -B --quiet --no-print-directory build-priority 'DEFS+=-DDEBUG_GRADE' 展开命令（非重跑评分），trap.c 编译参数包含 -DDEBUG_GRADE -DTEST=priority -DTESTSTART=_binary_obj___user_priority_out_start -DTESTSIZE=_binary_obj___user_priority_out_size。riscv64-unknown-elf-strings obj/kern/trap/trap.o 确认实际对象含 End of Test. 和 EOT: kernel seems ok.。ticks 从零开始，TICK_NUM=100，gettime 返回 ticks × 10 毫秒。第 100 tick 时仅 1000 毫秒，而 user/priority.c 每 4000 次循环才检查一次时间，要求严格超过 2000 毫秒才退出。

grade.sh 设置 QEMU 的 CPU 时间上限 30 秒，以 -S 和 GDB 端口 1234 启动。生成的 gdb.in 连接 localhost:1234，在 readline（0xffffffffc020012e）下断点并继续。panic 进入 kmonitor 调用 readline，符合该停止路径；GDB 返回后脚本终止 QEMU。脚本未保留 GDB 控制台输出；本次计时 2.2s，已输出完整评分，不是 QEMU/GDB 等待超时或外层 120 秒超时。

### 完整串口输出

~~~text

OpenSBI v0.4 (Jul  2 2019 11:53:53)
   ____                    _____ ____ _____
  / __ \                  / ____|  _ \_   _|
 | |  | |_ __   ___ _ __ | (___ | |_) || |
 | |  | | '_ \ / _ \ '_ \ \___ \|  _ < | |
 | |__| | |_) |  __/ | | |____) | |_) || |_
  \____/| .__/ \___|_| |_|_____/|____/_____|
        | |
        |_|

Platform Name          : QEMU Virt Machine
Platform HART Features : RV64ACDFIMSU
Platform Max HARTs     : 8
Current Hart           : 0
Firmware Base          : 0x80000000
Firmware Size          : 112 KB
Runtime SBI Version    : 0.1

PMP0: 0x0000000080000000-0x000000008001ffff (A)
PMP1: 0x0000000000000000-0xffffffffffffffff (A,R,W,X)
(THU.CST) os is loading ...

Special kernel symbols:
  entry  0xc020004a (virtual)
  etext  0xc02067f8 (virtual)
  edata  0xc02cc6c8 (virtual)
  end    0xc02d0bb8 (virtual)
Kernel executable memory footprint: 835KB
DTB Init
HartID: 0
DTB Address: 0x82200000
Physical Memory from DTB:
  Base: 0x0000000080000000
  Size: 0x0000000008000000 (128 MB)
  End:  0x0000000087ffffff
DTB init completed
memory management: default_pmm_manager
page_init: detected RAM [0x0000000080000000, 0x0000000088000000)
page_init: managed end 0x0000000088000000, npage 557056, descriptors 32768
page_init: descriptors VA 0xffffffffc02d1000, PA [0x00000000802d1000, 0x00000000804d1000)
page_init: free RAM [0x00000000804d1000, 0x0000000088000000), 31535 pages
check_alloc_page() succeeded!
check_pgdir() succeeded!
check_boot_pgdir() succeeded!
use SLOB allocator
kmalloc_init() succeeded!
check_vma_struct() succeeded!
check_vmm() succeeded.
sched class: RR_scheduler
[Test RR Scheduler] PASS
[Test Stride Scheduler] PASS
++ setup timer interrupts
kernel_execve: pid = 2, name = "priority".
set priority to 6
main: fork ok,now need to wait pids.
set priority to 1
set priority to 2
set priority to 3
set priority to 4
set priority to 5
100 ticks
End of Test.
kernel panic at kern/trap/trap.c:27:
    EOT: kernel seems ok.
~~~

### 主工程前后核对

以下命令前后输出相同。默认 RR 和 hello 镜像未变。主工程仅追加两份报告，Lab5 未改动。

~~~bash
rg 'sched_class = &|\.name = "RR_scheduler"' kern/schedule/{sched,default_sched}.c; riscv64-unknown-elf-nm -u obj/kern/process/proc.o | rg '_binary_obj___user_'; sha256sum bin/ucore.img; find kern libs tools user -type f -print0 | sort -z | xargs -0 sha256sum | sha256sum
~~~
~~~text
kern/schedule/default_sched.c:    .name = "RR_scheduler",
kern/schedule/sched.c:    sched_class = &default_sched_class;
                 U _binary_obj___user_hello_out_size
                 U _binary_obj___user_hello_out_start
3c3ee3d3c355d4a17839dbfc74187fe1bdf883462c8f04d0443f9e639b5f29a8  bin/ucore.img
4b4072b79a6438c4c41fe909f745bbcf52c990104f4874b89868c6f67a49d7ca  -
~~~

## 2026-12-17 · Lab6 第二十三步：修复评分提前终止

基线 30/60（make 退出 2）。原 print_ticks 在第 100 tick 触发 EOT panic，早于 priority 的 2000 毫秒门槛。本次仅移走这条人工结束路径。真实失败仍按原逻辑 panic。时钟频率、100 tick 周期、默认 RR、测试与评分规则均未改变。

### 经验证后合入的差异

~~~diff
--- a/kern/trap/trap.c
+++ b/kern/trap/trap.c
@@ -22,10 +22,6 @@
 static void print_ticks()
 {
     cprintf("%d ticks\n", TICK_NUM);
-#ifdef DEBUG_GRADE
-    cprintf("End of Test.\n");
-    panic("EOT: kernel seems ok.");
-#endif
 }
 
 /* idt_init - initialize IDT to each of the entry points in kern/trap/vectors.S */
--- a/kern/process/proc.c
+++ b/kern/process/proc.c
@@ -12,6 +12,7 @@
 #include <stdlib.h>
 #include <assert.h>
 #include <unistd.h>
+#include <sbi.h>
 
 /* ------------- process/thread mechanism design&implementation -------------
 (an simplified Linux process/thread mechanism )
@@ -976,6 +977,9 @@
         panic("init: resource accounting mismatch after child reaping");
     }
     cprintf("init check memory pass.\n");
+#ifdef DEBUG_GRADE
+    sbi_shutdown();
+#endif
 
     for (;;)
     {
~~~

### 官方评分

在 /tmp/lab6-eot.FplplFtD/official 修改源码后，先复制到独立普通构建目录 normal，再运行官方评分。端口 1234 空闲，仅指定外置 GRADE_TMP，DEBUG_GRADE 由原 tools/grade.sh 自行启用。另用后台只读文件描述符保留 .qemu.out，防止成功清理时丢失串口。

~~~bash
cd /tmp/lab6-eot.FplplFtD/official
grade=/tmp/lab6-eot-grade.i5D0Pdy6
timeout -k 5s 120s make grade GRADE_TMP="$grade" 2>&1 | tee ../grade.log
status=${PIPESTATUS[0]}
printf '%s\n' "$status" > ../grade.status
~~~

| 项目 | 基线 | 修复后 |
|---|---:|---:|
| RR 断言 | 10/10 | 10/10 |
| Stride 断言 | 10/10 | 10/10 |
| priority | 0/30 | 30/30 |
| 启动自检 | 10/10 | 10/10 |
| 总分 | 30/60 | **60/60** |

实际 make/timeout 退出码 0，非 tee 状态。priority 经过两次 100 ticks 后，五个子进程均退出，父进程在 2030 毫秒前后收齐 PID 3 至 7 的结果，打印 main: wait pids over、sched result: 1 1 1 1 1 和 all user-mode processes have quit.。活跃容量 704 字节、池页数 2、空闲页数 31531 均恢复基线。最后一行为 init check memory pass.，随后评分分支调用 sbi_shutdown()，无 EOT 或 panic。宿主评分脚本随后判分。

### 普通模式

~~~bash
cd /tmp/lab6-eot.FplplFtD/normal
make > ../normal-build.log 2>&1
timeout -k 2s 10s make qemu > ../hello-serial.log 2>&1
~~~

make 退出 0。RR_scheduler 装载 hello，出现 hello pass. 和 init check memory pass.；活跃容量 704、池页数 2、空闲页数 31532 均未变。之后仍有 8 行 100 ticks，外层 timeout 发送 SIGTERM，退出 124，仅表示普通模式观察结束。

两项均通过后才应用同一补丁到主工程。cmp 确认主工程两份源码和两个副本一致，Makefile、评分脚本、注入器、测试文件及 priority 源码一致。主工程 bin/ucore.img 保持原 SHA-256：3c3ee3d3c355d4a17839dbfc74187fe1bdf883462c8f04d0443f9e639b5f29a8。未开展 Challenge 1，未提交、推送。

原始日志已复制并与副本逐字节核对：[评分摘要](grade-fix/grade.log)、[评分退出码](grade-fix/grade.status)、[评分串口](grade-fix/grade-serial.log)、[普通构建](grade-fix/normal-build.log)、[普通串口](grade-fix/hello-serial.log)。

## 2026-12-17 · Challenge 1 第一轮：非抢占式 FIFO

主机 oslabubuntu。先在 /tmp/lab6-fifo.VoMhuWJj/rr 添加调度补丁，复制到 /tmp/lab6-fifo.VoMhuWJj/fifo 后仅在 FIFO 副本的 user/ 加入 abc.c。两项验证通过后将相同调度补丁合入主工程。cmp 确认三份调度源码一致，测试源码与 [fifo/abc.c](fifo/abc.c) 一致。

### 实现与默认配置

新增 kern/schedule/default_sched_fifo.c 的 fifo_sched_class 和五个回调，kern/schedule/default_sched.h 增加声明。kern/schedule/sched.c 的 sched_init() 仅在定义 LAB6_SCHED_FIFO 时选择 FIFO_scheduler，否则仍选默认 RR_scheduler。Makefile 已自动收集 kern/schedule 的 C 文件，无需修改。FIFO 维护双向链表、rq 和 proc_num，队尾加入、队首选取、空队列返回 NULL，出队重置节点和归属。时钟回调不扣时间片，也不清除显式调度请求。主动让出、阻塞、退出、idle、proc_run 仍由原框架处理。未修改 RR、Stride、评分退出逻辑、系统调用、PCB 或官方测试。

### 真实内核 FIFO 验证

在干净副本执行以下命令。构建退出 0（原 user/testbss.c:29 数组越界警告）；QEMU 退出 124，资源检查后仍有周期时钟输出，10 秒后 timeout 发送 SIGTERM。

~~~bash
cd /tmp/lab6-fifo.VoMhuWJj/fifo
make build-abc 'DEFS+=-DLAB6_SCHED_FIFO' > ../fifo-build.log 2>&1
timeout -k 2s 10s qemu-system-riscv64 -machine virt -nographic -bios default -device loader,file=bin/ucore.img,addr=0x80200000 > ../fifo-serial.log 2>&1
~~~

复现时从主工程新建干净目录，下列命令不修改主工程。切换编译宏时使用新目录，避免复用旧调度对象。

~~~bash
cd /home/student/oslab/lab6-work
work=$(mktemp -d /tmp/lab6-abc.XXXXXXXX)
cp -a Makefile CMakeLists.txt kern libs tools user "$work/"
cp report/fifo/abc.c "$work/user/abc.c"
cd "$work"
make build-abc 'DEFS+=-DLAB6_SCHED_FIFO'
timeout -k 2s 10s qemu-system-riscv64 -machine virt -nographic -bios default -device loader,file=bin/ucore.img,addr=0x80200000
~~~

串口显示 sched class: FIFO_scheduler，PID 2 装载 abc。父进程按 A、B、C 顺序 fork，全部创建后才 waitpid。do_fork 在返回 PID 之前同步调用 wakeup_proc 入队，因此父进程的 ready 是完成入队后的确认时间，不是内核直接采样。三个 ready 均先于首条 start。子进程在 fork 返回后的第一处分支读取时间，打印 start 后重新取时，执行固定次数的无系统调用、无主动让出的 volatile 整数计算，记录结束时间和校验值，随后退出。

| 任务 | PID | 循环次数 | 入队确认 ms | 首次运行 ms | 计算完成 ms | 计算段耗时 ms | 校验值 |
|---|---:|---:|---:|---:|---:|---:|---:|
| A | 3 | 200000000 | 10 | 20 | 660 | 640 | 2901053953 |
| B | 4 | 30000000 | 10 | 660 | 770 | 110 | 2630463361 |
| C | 5 | 10000000 | 20 | 770 | 810 | 40 | 818035329 |

RR 的 MAX_TIME_SLICE 为 5 tick，每 tick 10 ms，即 50 ms。A 的计算段跨 64 tick，约为 12.8 个 RR 时间片。日志顺序为 A 开始 → A 完成 → B 开始 → B 完成 → C 开始 → C 完成。时间分辨率为 10 ms，相同时间戳按串口顺序判断。B、C 在 A 计算期间均未开始。父进程逐一确认零退出码并打印 ABC reaped。活跃容量 704 字节、池页数 2、空闲页数 31520 均恢复初值，init check memory pass.。后续对比宜保持循环次数不变，运行毫秒数可随宿主负载波动。

### 独立默认 RR 评分

未加入 abc.c，未定义 LAB6_SCHED_FIFO，端口 1234 空闲。后台以只读文件描述符保留评分串口。

~~~bash
cd /tmp/lab6-fifo.VoMhuWJj/rr
grade=/tmp/lab6-rr-grade.XhTdBk53
timeout -k 5s 120s make grade GRADE_TMP="$grade" 2>&1 | tee ../grade.log
status=${PIPESTATUS[0]}
printf '%s\n' "$status" > ../grade.status
~~~

串口确认 RR_scheduler 运行 priority。RR 10/10、Stride 10/10、priority 30/30、启动自检 10/10，总分 **60/60**，实际 make/timeout 退出码 **0**。主工程 proc.o 仍引用 hello，bin/ucore.img 的 SHA-256 仍为 3c3ee3d3c355d4a17839dbfc74187fe1bdf883462c8f04d0443f9e639b5f29a8。未实现其他算法，未提交或推送。

[测试源码](fifo/abc.c) · [构建输出](fifo/fifo-build.log) · [FIFO 串口](fifo/fifo-serial.log) · [RR 评分](fifo/grade.log) · [退出码](fifo/grade.status) · [RR 串口](fifo/rr-serial.log)

## 2026-12-17 · Challenge 1 第二轮：非抢占式 SJF

在 /tmp/lab6-sjf.8LGNriGl/rr 中实现，复制到 /tmp/lab6-sjf.8LGNriGl/sjf 后仅在后者的 user/ 放入 abc.c。先验证 SJF，再独立复跑默认 RR 评分。两项均通过后合入主工程，cmp 核实两副本与主工程改动文件一致。主工程未添加默认用户测试，proc.o 仍引用 hello，bin/ucore.img SHA-256 未变：3c3ee3d3c355d4a17839dbfc74187fe1bdf883462c8f04d0443f9e639b5f29a8。

### 调度与提示 ABI

仅 LAB6_SCHED_SJF 开启时选择 SJF_scheduler；同时启用 FIFO 和 SJF 时编译报错。默认使用 RR，原 Stride 类和评分退出逻辑不变。与 FIFO 共用 init、enqueue、dequeue 和不抢占的 proc_tick。sjf_pick_next 从队首扫描，优先选最小非零提示，只在严格更小时替换候选；相同提示按队列顺序，无提示排在有提示之后且彼此 FIFO。空队列返回 NULL。提示是固定的教学估计值，不是实际耗时；持续到达的短任务可能推迟长任务或无提示任务。

普通 fork() → sys_fork() → syscall(SYS_fork, 0, 0)，RV64 a0 为调用号 2，a1 为 0。显式 fork_with_burst(hint) 经 sys_fork_with_burst 把 64 位 hint 传入 a1。内核从陷阱帧取得 arg[0]，仅在 SJF 且非零时进入 do_fork_with_burst，先校验再缩窄，接受 1 至 2147483647，超限（含负数转为无符号值）返回 -E_INVAL，分配 PCB 前即拒绝。零按普通 fork 处理。do_fork 签名及内核线程的 CLONE_VM 路径不变，均传零给 fork_common。仅 SJF 构建在 PCB 增加 sjf_burst，设置在首次 wakeup_proc 之前。未增加调用号。

### 测试与实际输出

[测试源码](sjf/abc.c) 保留 FIFO 的计算循环、轮数和校验值。运行目录 /tmp/lab6-sjf.8LGNriGl/sjf，实际命令如下。make 退出 0（原 testbss.c:29 越界警告），QEMU 在回收后继续输出时钟日志，15 秒时由 timeout 停止，退出 124。

~~~bash
make build-abc 'DEFS+=-DLAB6_SCHED_SJF' > ../sjf-build.log 2>&1
timeout -k 2s 15s qemu-system-riscv64 -machine virt -nographic -bios default -device loader,file=bin/ucore.img,addr=0x80200000 > ../sjf-serial.log 2>&1
~~~

复现时从主工程执行以下步骤，然后在新目录执行上面两条命令。独立构建避免旧对象混用不同 PCB 布局。

~~~bash
cd /home/student/oslab/lab6-work
root=$(mktemp -d /tmp/lab6-sjf-replay.XXXXXXXX)
mkdir "$root/sjf"
cp -a Makefile CMakeLists.txt kern libs tools user "$root/sjf/"
cp report/sjf/abc.c "$root/sjf/user/abc.c"
cd "$root/sjf"
~~~

串口确认 sched class: SJF_scheduler，PID 2 执行 abc。父进程按 A、B、C 顺序 fork，fork 在同步完成 wakeup_proc 入队后才返回 PID，ready 为父进程确认时间而非直接测量入队指令。父进程无主动让出，全部创建后才 waitpid；四组均先出现三条 ready 再出现首条 start。因此三个子进程在首次选取前都已就绪。时钟精度 10 ms，同一时间戳按串口顺序判断。

| 任务 | PID | 提示（循环次数） | 入队确认 ms | 首次运行 ms | 完成 ms | 计算段 ms | 校验值 |
|---|---:|---:|---:|---:|---:|---:|---:|
| A | 3 | 200000000 | 10 | 170 | 840 | 660 | 2901053953 |
| B | 4 | 30000000 | 20 | 70 | 170 | 100 | 2630463361 |
| C | 5 | 10000000 | 20 | 20 | 60 | 40 | 818035329 |

FIFO 基线 A → B → C；本轮按实际循环次数提示 C → B → A。每个任务均先完成才开始下一个。下表是补测，时间为首次运行至完成（ms）。

| 场景 | A/B/C 提示 | 实际顺序与时刻 |
|---|---|---|
| equal | 100 / 100 / 100 | A 860–1500 → B 1500–1600 → C 1600–1630 |
| plain | 全部使用普通 fork() | A 1650–2280 → B 2280–2380 → C 2380–2410 |
| mixed | 0 / 30000000 / 0 | B 2440–2540 → A 2540–3180 → C 3190–3220 |

日志检查四组顺序及各任务校验值全部通过，四次 ABC reaped。0x80000000、0x100000001 和 (uint64_t)-1 均返回 -E_INVAL，wait() 返回 -E_BAD_PROC，未产生子进程。资源统计为 704 → 704 字节、池页 2 → 2、空闲页 31516 → 31516，出现 init check memory pass.。

### 默认 RR 官方回归

~~~bash
cd /tmp/lab6-sjf.8LGNriGl/rr
grade=/tmp/lab6-sjf-grade.lftru7HK
timeout -k 5s 120s make grade GRADE_TMP="$grade" 2>&1 | tee ../grade.log
status=${PIPESTATUS[0]}
printf '%s\n' "$status" > ../grade.status
~~~

默认配置未加 SJF 宏或 abc 测试，独立注入目录在副本外。串口确认 RR_scheduler、priority、两项调度断言 PASS 和资源回收成功。RR 10/10、Stride 10/10、priority 30/30、启动自检 10/10；**总分 60/60，真实退出码 0**。

[构建日志](sjf/sjf-build.log) · [SJF 串口](sjf/sjf-serial.log) · [RR 评分](sjf/grade.log) · [退出码](sjf/grade.status) · [RR 串口](sjf/rr-serial.log)

### 代码差异

[完整统一差异](sjf/sjf.patch)

~~~diff
--- a/kern/schedule/default_sched.h
+++ b/kern/schedule/default_sched.h
@@ -6,6 +6,9 @@
 extern struct sched_class default_sched_class;
 extern struct sched_class stride_sched_class;
 extern struct sched_class fifo_sched_class;
+#ifdef LAB6_SCHED_SJF
+extern struct sched_class sjf_sched_class;
+#endif
 
 #endif /* !__KERN_SCHEDULE_SCHED_RR_H__ */
 
--- a/kern/schedule/sched.c
+++ b/kern/schedule/sched.c
@@ -52,7 +52,11 @@
 {
     list_init(&timer_list);
 
-#ifdef LAB6_SCHED_FIFO
+#if defined(LAB6_SCHED_SJF) && defined(LAB6_SCHED_FIFO)
+#error "Select only one scheduler"
+#elif defined(LAB6_SCHED_SJF)
+    sched_class = &sjf_sched_class;
+#elif defined(LAB6_SCHED_FIFO)
     sched_class = &fifo_sched_class;
 #else
     sched_class = &default_sched_class;
--- a/kern/schedule/default_sched_fifo.c
+++ b/kern/schedule/default_sched_fifo.c
@@ -47,3 +47,30 @@
     .pick_next = fifo_pick_next,
     .proc_tick = fifo_proc_tick,
 };
+
+#ifdef LAB6_SCHED_SJF
+static struct proc_struct *sjf_pick_next(struct run_queue *rq)
+{
+    struct proc_struct *best = NULL;
+    list_entry_t *head = &rq->run_list;
+    for (list_entry_t *link = list_next(head); link != head; link = list_next(link))
+    {
+        struct proc_struct *candidate = le2proc(link, run_link);
+        if (best == NULL || (candidate->sjf_burst != 0 &&
+            (best->sjf_burst == 0 || candidate->sjf_burst < best->sjf_burst)))
+        {
+            best = candidate;
+        }
+    }
+    return best;
+}
+
+struct sched_class sjf_sched_class = {
+    .name = "SJF_scheduler",
+    .init = fifo_init,
+    .enqueue = fifo_enqueue,
+    .dequeue = fifo_dequeue,
+    .pick_next = sjf_pick_next,
+    .proc_tick = fifo_proc_tick,
+};
+#endif
--- a/kern/process/proc.h
+++ b/kern/process/proc.h
@@ -65,6 +65,9 @@
     skew_heap_entry_t lab6_run_pool;        // For lab6 only: the entry in the run pool
     uint32_t lab6_stride;                   // For lab6 only: the current stride of the process
     uint32_t lab6_priority;                 // For lab6 only: the priority of process, set by lab6_set_priority(uint32_t)
+#ifdef LAB6_SCHED_SJF
+    uint32_t sjf_burst;
+#endif
 };
 
 #define PF_EXITING 0x00000001 // getting shutdown
@@ -90,6 +93,9 @@
 
 struct proc_struct *find_proc(int pid);
 int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf);
+#ifdef LAB6_SCHED_SJF
+int do_fork_with_burst(struct trapframe *tf, uint64_t hint);
+#endif
 int do_exit(int error_code);
 int do_yield(void);
 int do_execve(const char *name, size_t len, unsigned char *binary, size_t size);
--- a/kern/process/proc.c
+++ b/kern/process/proc.c
@@ -402,7 +402,8 @@
     return 0;
 }
 
-int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf)
+static int fork_common(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf,
+                       uint32_t burst)
 {
     if (nr_process >= MAX_PROCESS)
     {
@@ -414,6 +415,9 @@
         return -E_NO_MEM;
     }
     proc->parent = current;
+#ifdef LAB6_SCHED_SJF
+    proc->sjf_burst = burst;
+#endif
 
     int ret = setup_kstack(proc);
     if (ret != 0)
@@ -455,6 +459,22 @@
     return ret;
 }
 
+int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf)
+{
+    return fork_common(clone_flags, stack, tf, 0);
+}
+
+#ifdef LAB6_SCHED_SJF
+int do_fork_with_burst(struct trapframe *tf, uint64_t hint)
+{
+    if (hint > 0x7fffffffU)
+    {
+        return -E_INVAL;
+    }
+    return fork_common(0, tf->gpr.sp, tf, (uint32_t)hint);
+}
+#endif
+
 static bool proc_buffer_ok(struct mm_struct *mm, uintptr_t addr, size_t len,
                            bool write)
 {
--- a/kern/syscall/syscall.c
+++ b/kern/syscall/syscall.c
@@ -18,6 +18,12 @@
 static int sys_fork(uint64_t arg[])
 {
     struct trapframe *tf = current->tf;
+#ifdef LAB6_SCHED_SJF
+    if (arg[0] != 0)
+    {
+        return do_fork_with_burst(tf, arg[0]);
+    }
+#endif
     return do_fork(0, tf->gpr.sp, tf);
 }
 
--- a/user/libs/syscall.h
+++ b/user/libs/syscall.h
@@ -3,6 +3,9 @@
 
 int sys_exit(int64_t error_code);
 int sys_fork(void);
+#ifdef LAB6_SCHED_SJF
+int sys_fork_with_burst(uint64_t hint);
+#endif
 int sys_wait(int64_t pid, int *store);
 int sys_yield(void);
 int sys_kill(int64_t pid);
--- a/user/libs/syscall.c
+++ b/user/libs/syscall.c
@@ -27,6 +27,13 @@
     return syscall(SYS_fork, 0, 0);
 }
 
+#ifdef LAB6_SCHED_SJF
+int
+sys_fork_with_burst(uint64_t hint) {
+    return syscall(SYS_fork, hint, 0);
+}
+#endif
+
 int
 sys_wait(int64_t pid, int *store) {
     return syscall(SYS_wait, (uintptr_t)pid, (uintptr_t)store);
--- a/user/libs/ulib.h
+++ b/user/libs/ulib.h
@@ -25,6 +25,9 @@
 
 void __noreturn exit(int error_code);
 int fork(void);
+#ifdef LAB6_SCHED_SJF
+int fork_with_burst(uint64_t hint);
+#endif
 int wait(void);
 int waitpid(int pid, int *store);
 void yield(void);
--- a/user/libs/ulib.c
+++ b/user/libs/ulib.c
@@ -15,6 +15,13 @@
     return sys_fork();
 }
 
+#ifdef LAB6_SCHED_SJF
+int
+fork_with_burst(uint64_t hint) {
+    return sys_fork_with_burst(hint);
+}
+#endif
+
 int
 wait(void) {
     return sys_wait(0, NULL);
~~~

## 2026-12-17 · Challenge 1 第三轮：统一负载对比

[完整对比报告及复现步骤](challenge1/README.md) · [逐次数据](challenge1/runs.csv) · [任务时刻](challenge1/tasks.csv) · [等待区间](challenge1/waits.csv) · [原始事件](challenge1/events.csv) · [六组汇总](challenge1/summary.csv) · [实际命令、状态与日志索引](challenge1/raw/commands.jsonl)

在主工程根目录执行 python3 report/challenge1/run.py report/challenge1/raw 和 python3 report/challenge1/analyze.py report/challenge1/raw，均退出 0。临时根目录 /tmp/lab6-abc-79z9n4gz 下的六个独立副本使用统一内核事件测量。每种策略按 ABC、CBA 分别启动 3 次，相同单 hart、128 MiB QEMU 配置。DEBUG_GRADE 仅用于原有回收成功后关机。6 次构建、18 次运行均退出 0，无无效样本。每次前三个子任务事件均按预设顺序入队后才开始选取。54 项计算校验和 18 次 init check memory pass. 全部通过。530 条事件、145 段等待、三项时间指标及吞吐量已经复核。

| 入队 | 策略 | 首次选取 | 退出 | 平均响应 ms | 平均等待 ms | 平均周转 ms | 整批耗时 ms | 吞吐量 任务/s |
|---|---|---|---|---:|---:|---:|---:|---:|
| ABC | RR | ABC | CBA | 69.21 | 183.10 | 502.41 | 979.24 | 3.074 |
| ABC | FIFO | ABC | ABC | 558.68 | 558.68 | 867.81 | 943.86 | 3.179 |
| ABC | SJF | CBA | CBA | 77.97 | 77.97 | 423.76 | 1053.27 | 2.903 |
| CBA | RR | CBA | CBA | 51.80 | 112.19 | 422.46 | 948.66 | 3.162 |
| CBA | FIFO | CBA | CBA | 79.92 | 79.92 | 394.15 | 959.07 | 3.135 |
| CBA | SJF | CBA | CBA | 78.15 | 78.15 | 381.61 | 928.55 | 3.233 |

在 ABC 组，FIFO 长任务阻塞后续短任务；SJF 用预先给出的循环次数提示优先完成短任务，但 A 的首次等待由 FIFO 的 16.27 ms 增至 181.43 ms。RR 两组平均响应最快，但累计等待包含多次入队。CBA 组中 FIFO 和 SJF 次序相同。SJF-ABC 第 2 次耗时 1267.34 ms，满足有效条件并保留，不凭三次均值推断吞吐量固定排名。

主工程 kern、libs、user、tools 文件内容聚合哈希前后相同（2d119f7b7fe605abba8d9374cde0bcddc06bb20603744ace3630873f5a9fe822），默认 RR + hello 未变，bin/ucore.img SHA-256 仍为 3c3ee3d3c355d4a17839dbfc74187fe1bdf883462c8f04d0443f9e639b5f29a8。既有官方 60/60 为前序记录，本轮没有改动评分条件或重跑评分。

## 2026-12-17 · 正式实验报告与证据核对

新增 [Lab6 正式报告](report.md)，覆盖模块一六问和调度流程图、RR 与 Lab5 对照、Stride 比例推导及回绕证明、Challenge 1 六组均值与长任务对比、评分修复和交付清单。只读核对 Lab5 源码；将 /tmp/lab6-official.EKzly1OI/ 的 grade.log、grade.status、serial.log 和 gdb.in 原样保存到 [grade-baseline/](grade-baseline/)，cmp 确认一致。早期进度中对 GDB 到达 readline 的表述需以正式报告为准：panic 先调用 sbi_shutdown，未留存断点命中证据。

在独立临时目录复制原始日志后运行 python3 report/challenge1/analyze.py "$tmp/raw"（状态 0）：18 次有效、54 个任务、145 段等待、0 次拒绝。cmp 核对五份 CSV 全部一致。在临时 kern 副本执行 apply_patch < report/challenge1/trace.patch 成功（补丁使用主工程绝对路径）。核对正式报告中 124 个相对链接及行号范围，其中 24 个指向提示词；从原串口和评分文件核实 30/60、60/60、RR/Stride 比例与各次状态，逐项核对六组均值及 A 表，确认 30 条补丁、构建与启动命令的日志存在且状态均为 0。未重跑评分或 QEMU。

待提交前核实姓名、学号、实际分工及四处 YOUR CODE 标记。指导书原文和早期临时 Stride 宿主机测试驱动等缺件已列入报告。未改动主工程源码、镜像或评分脚本，未提交或推送。

## 2026-12-17 · 署名与提交前验收

### 已通过

- [正式报告第七节](report.md#L317)和首页已填写分工。母焯行（2513960，模块一）：kern/process/proc.c:107、kern/trap/trap.c:94；罗熙媛（2514039，模块二）：kern/schedule/default_sched.c:7；谢北宸（2513513，模块三与 Challenge 1）：kern/schedule/default_sched_stride.c:8。逐字节核对修改前副本，仅四处 YOUR CODE 被对应学号替换，其余注释、换行、源码、Makefile、评分工具与测试不变。报告链接、行号、标记编号与学号一致。
- 主机 oslabubuntu，评分前 1234 端口无监听。将署名后工程的 Makefile、CMakeLists.txt、kern、libs、tools、user 复制到新目录，未带入 obj 或 bin；另用新建的外置 GRADE_TMP。未指定调度器或覆盖评分宏。实际执行：

~~~bash
cd /tmp/lab6-final.8NZAxYBe/src
grade=/tmp/lab6-final-grade.jno4iz5Z
timeout -k 5s 120s make grade GRADE_TMP="$grade" 2>&1 | tee ../grade.log
status=${PIPESTATUS[0]}
printf '%s\n' "$status" > ../grade.status
~~~

- [评分摘要](final-grade/grade.log)：RR 10/10、Stride 10/10、priority 30/30、启动自检 10/10，**总分 60/60**；[真实退出码](final-grade/grade.status)为 **0**。后台只读保留评分临时目录的串口文件描述符，得到[完整串口](final-grade/grade-serial.log)。确认 RR_scheduler 运行 priority，两个调度断言均 PASS，main: wait pids over、sched result: 1 1 1 1 1、init check memory pass. 均出现。活跃堆容量 704 → 704 字节，池页数 2 → 2，空闲页数 31531 → 31531。三份日志已与临时副本逐字节核对。
- 主工程仍默认 RR + hello，proc.o 引用 hello，bin/ucore.img 的 SHA-256 仍为 3c3ee3d3c355d4a17839dbfc74187fe1bdf883462c8f04d0443f9e639b5f29a8。
- 已核对磁盘交付内容：源码及构建文件、[正式报告](report.md)、[完整提示词](prompt.md)、进度记录、历史日志、[Challenge 1 复现说明](challenge1/README.md)、abc.c、trace.patch、run.py、analyze.py、原始命令索引、18 份串口和五份 CSV。临时副本应用测量补丁成功，python3 report/challenge1/analyze.py "$root/replay/raw" 退出 0，复算 18 次有效、54 个任务、145 段等待，0 次拒绝；五份 CSV 与存档完全一致。未重跑这 18 次历史实验。

### 仍需处理

主工程运行 git --no-optional-locks status --short --untracked-files=normal 返回 128（不是 Git 仓库）。文件在磁盘上齐全，但无法据此确认哪些文件会被 Git 跟踪或忽略。提交前需确认实际仓库或课程提交目录及打包要求，特别检查 report/ 下的 .log、.serial、CSV、补丁、脚本、提示词与本轮验收记录是否都包含在交付物中。仅查看 Git 状态，未初始化仓库、暂存、提交或推送。
