## 2026-11-27 · Lab5 前序适配第一阶段

### 环境和参考依据

Ubuntu 20.04.6 LTS，实际工作目录为 `/home/student/oslab/lab5-work`。读取了 `/home/student/oslab/lab4-work` 中对应的四份源码。交叉编译器为 SiFive RISC-V GCC 10.2.0，QEMU、RISC-V GDB、宿主 GDB、make 和 Python 3 均可定位。

- `kern/mm/pmm.c` 依据 Lab4 的 `page_init`、`page_insert` 和 `page_remove`。读取 DTB 的 `get_memory_base()` 和 `get_memory_size()`，核验 DRAM 基址，按 `KERNTOP - PHYSICAL_MEMORY_OFFSET` 限制上界。页大小为 4096 字节，`nbase = DRAM_BASE / PGSIZE`，`npage` 是管理上界的 PPN，`pages[i]` 对应 PPN `nbase + i`。通过 `PADDR` 和 `va_pa_offset` 转换描述符地址，保留内核和描述符所占内存，登记其后完整的空闲页。已核对 `KADDR` 和启动 Sv39 直接映射。
- 映射操作复用 Lab5 的 `get_pte`、`page_remove_pte` 和 `pte_create`。同页更新抵消新增引用，替换和删除通过已有辅助函数撤销旧引用，`sfence.vma` 增加编译器内存屏障。取不到 PTE 时返回 `-E_NO_MEM`，数据页引用计数未改变，已有 `get_pte` 可能保留此次已创建的中间页表。保留 Lab5 的 `unmap_range`、`exit_range`、`pgdir_alloc_page` 和 PMM 检查。
- `kern/mm/default_pmm.c` 依据 Lab4 的 `best_fit_*`。定义头文件声明的外部 `free_area` 和 `default_pmm_manager`，按最小适配块分配，支持分割和页数统计。登记与释放共用地址有序插入及相邻块合并逻辑。管理器使用 Lab5 本身的 `default_check`，原有 `basic_check` 和 `default_check` 保留。
- `kern/schedule/sched.c` 移植 Lab4 的 `schedule`，核对 Lab5 的 `proc_list`、`list_link`、`state`、`need_resched`、`runs` 及 idle 约定。在本地中断保护下从当前位置向后有限遍历，允许重选当前进程，idle 保底。增加选中进程的运行计数，仅在目标变化时调用 `proc_run`，随后恢复中断状态。保留 Lab5 的 `wakeup_proc`。
- `kern/process/switch.S` 移植 Lab4 的 `switch_to`。用 `a0`、`a1` 分别寻址旧和新上下文，保存和恢复 `ra`、`sp`、`s0` 至 `s11`，以恢复后的 `ra` 作为继续执行位置。

### 验证命令和结果

在目标目录执行以下命令，其中 `work` 指向本轮的临时验证目录。使用原 Makefile 的编译器、预处理器和编译选项，四个对象均成功生成，无警告。

```bash
work=/tmp/lab5-stage1.RaYGEN
make V= OBJDIR="$work/target-obj" BINDIR="$work/target-bin" \
  "$work/target-obj"/kern/{mm/pmm,mm/default_pmm,schedule/sched,process/switch}.o
```

在使用相同编译规则的临时构建副本中执行以下命令。GDB 从目标对象的调试信息读出 `struct Page` 大小为 64 字节，`ref`、`flags`、`property`、`page_link`、`pra_page_link`、`pra_vaddr` 的偏移分别为 0、8、16、24、40、56。RV64 `REGBYTES = 8`，`struct context` 大小为 112 字节，反汇编的 14 对读写偏移与结构体的 0 至 104 字节偏移逐项一致，末尾为 `ret`。

```bash
cd "$work/build"
riscv64-unknown-elf-gdb -batch \
  -ex 'file obj/kern/mm/pmm.o' -ex 'ptype /o struct Page' \
  -ex 'file obj/kern/schedule/sched.o' -ex 'ptype /o struct context'
riscv64-unknown-elf-objdump -d obj/kern/process/switch.o
make -k
```

完整构建退出码为 2，未进入内核链接。直接错误为 `kern/syscall/syscall.c` 的系统调用表引用了九个未声明的处理函数，即 `sys_exit`、`sys_fork`、`sys_wait`、`sys_exec`、`sys_yield`、`sys_kill`、`sys_getpid`、`sys_putc`、`sys_pgdir`。Trap 编译还报告缺少 `interrupt_handler` 和 `exception_handler` 的声明，Trap 对象的未定义符号也包括它们及 `do_exit`。起始代码中的进程创建与用户进程生命周期代码、地址空间复制代码（如 `copy_mm`、`dup_mmap`、`copy_range`）仍待实现。构建还出现了原有 `kmalloc.c` 指针转换和 `user/testbss.c` 下标越界警告。未添加空桩，未执行 QEMU 启动、内核运行时自检、用户程序或整套评分。

`diff -qr "$work/starter" "$work/before"` 确认备份内容与修改前快照一致。最终对照快照检查文件内容，差异仅为四个指定源码及新增的 `report/prompt.md`、`report/progress.md`。`sha256sum -c "$work/lab4.sha256"` 确认参考工程中读取的四份源文件内容一致。未执行提交或推送。

## 2026-11-27 · Trap、用户态系统调用与页表诊断

### 修改范围和行为

- `kern/trap/trapentry.S` 保留 `SAVE_ALL`、`__trapret`、`forkrets` 和 `sret`。入口将当前帧地址放入 `a0` 后调用 `trap`。恢复时使用帧中的 `sepc` 和 `sstatus`，保持 SIE 关闭直到 `sret` 从 SPIE 恢复中断状态，最后恢复 `sp`。返回 U 态时将帧末尾的内核栈指针写入 `sscratch`，下次用户 Trap 通过原入口换栈。返回 S 态时清零 `sscratch`，与入口清零后的嵌套内核 Trap 约定配对。
- `kern/trap/trap.c` 在用户 `ecall` 分发前将 `epc` 前移 4 字节一次。其他用户异常打印现场并请求 `do_exit(-E_KILLED)`，内核异常打印诊断后停止。后续 COW 需要为可恢复的写页异常补充分支。时钟中断先预约下一次事件并递增 `ticks`，每 10 tick 在 `current` 存在时设置 `need_resched`，由原有的返回用户态检查调用 `schedule`。保留每 100 tick 打印及 `DEBUG_GRADE` 条件逻辑。
- `kern/syscall/syscall.c` 按用户库 ABI 从 `a0` 读取 RV64 全宽编号，并先检查范围和空表项。读取 `a1` 至 `a5`，将正常结果或 `-E_INVAL` 写回 `a0`。补齐九个包装函数，`fork` 使用帧中保存的用户 `sp`。包装层只传递用户指针，由后续 `do_wait`、`do_execve` 按各自语义验证访问范围及权限。本轮未实现这些函数。
- `kern/mm/pmm.c` 仅增加诊断所需头文件和 `print_pgdir` 实现。优先使用当前 `mm->pgdir` 的内核虚拟指针，缺少当前地址空间时回退到启动根表。按 Sv39 三层遍历，输出可达叶子的起始 VA、PA、长度及 `urwx` 标志，识别 1 GiB、2 MiB 和 4 KiB 叶子，报告无法继续的表项。只有下级表的物理页号通过管理范围检查后才用 `KADDR` 转换。此前的物理内存管理、页映射实现和检查保持原样。

### 验证命令与实测结果

在实际目标目录使用原 Makefile 执行对象编译，临时目录用于保存产物。四个对象文件全部编译或汇编成功，无警告。额外启用 `DEBUG_GRADE` 编译 Trap 对象也成功。

```bash
work=/tmp/lab5-stage2.JaTSb3
make V= OBJDIR="$work/obj" BINDIR="$work/bin" \
  "$work/obj"/kern/{trap/trapentry,trap/trap,syscall/syscall,mm/pmm}.o
make V= DEFS=-DDEBUG_GRADE OBJDIR="$work/debug-obj" BINDIR="$work/debug-bin" \
  "$work/debug-obj/kern/trap/trap.o"
riscv64-unknown-elf-gdb -batch -ex "file $work/obj/kern/trap/trap.o" \
  -ex 'ptype /o struct pushregs' -ex 'ptype /o struct trapframe'
riscv64-unknown-elf-objdump -dr "$work/obj/kern/trap/trapentry.o"
riscv64-unknown-elf-objdump -dr --disassemble=syscall "$work/obj/kern/syscall/syscall.o"
riscv64-unknown-elf-objdump -dr -j .text.trap "$work/obj/kern/trap/trap.o"
(cd "$work/build" && make -k)
sha256sum -c "$work/lab4.sha256"
```

GDB 确认 RV64 `pushregs` 为 256 字节，`trapframe` 为 288 字节，`status`、`epc` 分别位于 256、264 字节。对照源码和反汇编核对了 U/S 返回分支、保存和恢复槽位、`sp` 最后恢复、`epc` 只在用户 `ecall` 分发前前移一次、全宽越界和空表项返回 `-E_INVAL`，以及时钟只设置调度请求。首次自动核查把分发函数前部的同形加载指令误认成分发表访问，改为按指令顺序匹配后复验通过。这些是静态检查结果。

在同内容的临时构建副本中执行一次完整构建，退出码为 2。构建到达内核链接，实际未定义符号为 `proc_init`、`cpu_idle`、`proc_run`、`do_exit`、`do_fork`、`do_execve`、`do_wait`、`do_yield`、`do_kill`。进程创建、装载、复制和退出等后续模块仍待完成。本轮未添加空桩，也未运行 QEMU、用户程序或评分，尚无 Trap 返回、系统调用、页表打印的动态验证。

对照本轮开始前的文件快照，差异仅为本轮允许的四份源码、两份追加的报告和新增的 `report/stage2-validation.log`。此前的 Best-Fit、调度和上下文切换源文件逐字节一致，`pmm.c` 除诊断头文件和文件尾新增实现外逐字节一致。已读取的三份 Lab4 参考文件校验和一致。未执行 Git 提交或推送。

## 2026-11-27 · Lab5 功能模块二与进程基础适配

### 上轮核对

读取了实际 `kern/trap/trapentry.S`。其中 `__alltraps` 在 `SAVE_ALL` 后执行 `mv a0, sp` 和 `call trap`。 `RESTORE_ALL` 恢复 `sepc`、`sstatus` 和寄存器，按 SPP 写入 `sscratch`，最后恢复 `sp` 并由共享路径执行 `sret`。这与 stage2 进度和反汇编记录一致。与 stage2 构建副本 `cmp` 返回 0，本轮未改动该文件。

### 修改与接口配合

- 仅修改 `kern/process/proc.c`。参考 Lab4 对应文件的 `alloc_proc`、`copy_thread`、`kernel_thread`、`proc_init`、`cpu_idle` 和 `proc_run`，按 Lab5 结构及接口适配。PCB 清零覆盖新字段 `exit_code`、`wait_state` 和亲缘指针，链表节点单独初始化。名称复制以实际长度为限。idle 使用 PID 0 和 bootstack，计入数量，普通链表及哈希登记由后续 `do_fork` 通过 `hash_proc` 和 `set_links` 为子进程完成。init 使用 PID 1。`proc_run` 以根表物理地址调用实际已使用 Sv39 的 `lsatp`，执行 `sfence.vma` 后切换上下文。
- `kernel_thread` 用临时现场传递线程函数、参数和 `kernel_thread_entry`。`copy_thread` 将现场复制进新线程栈顶，设置 `forkret` 的首次上下文。内核线程恢复对齐的内核栈顶，用户 fork 使用传入的用户 SP。后续 `do_fork` 必须在临时现场失效前复制，完整登记 PID、哈希及亲缘后再唤醒子进程。
- `load_icode` 接受静态 RV64 小端 ELF，检查头部、程序头表和段的文件及虚拟范围、溢出前置条件、对齐、入口、空段和重叠。拒绝页粒度重叠。按段标志映射，Sv39 可写页同时具备读权限。先清零整页再复制文件覆盖部分，用户栈为 RW 且保留一个未映射的 guard page。限制 ELF 文件为 8 MiB、含栈虚拟映射为 32 MiB、程序头为 128 个、进程名输入为一页。装载器只在新用户页表中清除通用 PMM 写入非叶表项的 U 位。
- `do_execve` 对可信的内嵌镜像使用内核地址范围约定，对用户输入核对 VMA 权限和当前 PTE 权限。旧地址空间保持活动，直至名称暂存且镜像全部装入独立新页表。准备失败则释放新映像，保留原映像及现场。提交时先切换到启动页表并同步 TLB，再按引用计数释放旧地址空间，随后激活新页表并执行 `sfence.vma` 和 `fence.i`。释放路径遍历用户根表槽位，覆盖数据页及分配失败遗留的中间页表，再销毁根表、VMA 和 mm。共享内核映射保留。`kernel_execve` 分配临时现场，成功后向内核栈顶逆序复制并直接跳转 `forkrets`，让统一恢复路径通过 `sret` 首次进入 U 态。普通用户 exec 使用当前 Trap frame。
- `user_main` 默认使用 `hello`，定义 TEST 时使用 Makefile 提供的 TESTSTART 和 TESTSIZE。`init_main` 启动该线程并循环等待子进程，回收完成后保持休眠，可再次充当孤儿回收者。`do_wait` 支持指定或任意子进程，核对结果缓冲区权限，在本地中断保护下检查子进程、发布 `WT_CHILD` 并调度，醒来后重新核对。僵尸在同一保护范围内脱离哈希和亲缘树、更新计数，随后释放其内核栈和 PCB。idle、init 和当前进程不可被回收。后续 `do_exit` 需先释放或解除 mm，发布 ZOMBIE 和退出码，按亲缘链转交孤儿并唤醒等待者，随后调度，保证僵尸不会再运行。

### 实际验证

在目标目录执行原 Makefile 的对象规则，在同内容的临时副本执行一次完整构建。以下命令和原始输出记录在 `report/stage3-validation.log`。

```bash
work=/tmp/lab5-stage3.RCswLw
cmp kern/trap/trapentry.S /tmp/lab5-stage2.JaTSb3/build/kern/trap/trapentry.S
make V= OBJDIR="$work/obj" BINDIR="$work/bin" "$work/obj/kern/process/proc.o"
make V= DEFS="-DTEST=testbss -DTESTSTART=_binary_obj___user_testbss_out_start -DTESTSIZE=_binary_obj___user_testbss_out_size" \
  OBJDIR="$work/test-obj" BINDIR="$work/test-bin" "$work/test-obj/kern/process/proc.o"
riscv64-unknown-elf-gdb -batch -ex "file $work/obj/kern/process/proc.o" \
  -ex 'ptype /o struct proc_struct' -ex 'ptype /o struct context' -ex 'ptype /o struct trapframe'
riscv64-unknown-elf-nm -u "$work/obj/kern/process/proc.o" "$work/test-obj/kern/process/proc.o"
riscv64-unknown-elf-objdump -dr "$work/obj/kern/process/proc.o"
(cd "$work/build" && make -k)
(cd "$work/build" && riscv64-unknown-elf-readelf -h -lW obj/__user_{hello,testbss}.out)
sha256sum -c "$work/lab4.sha256"
```

- 默认和 `TEST=testbss` 的 `proc.o` 均编译成功且无警告，符号分别选择 `hello` 和 `testbss`。GDB 确认 PCB、context、Trap frame 分别为 264、112、288 字节，并核对了 PCB 新字段及现场偏移。反汇编确认 `proc_run` 中的 satp、TLB 与 switch 顺序，exec 的启动页表切换、新页表激活、`fence.i` 及首次启动尾跳转。用 readelf 和 Python 静态核对构建产出的 15 个用户 ELF，均满足本装载器支持的头部、段范围、入口和容量约束。
- 完整构建到达内核链接，退出码为 2，实际缺少 `do_fork`、`do_exit`、`do_yield`、`do_kill`。`copy_mm`、`dup_mmap`、`copy_range` 和 COW 也待实现。另出现既有的 `kmalloc.c` 指针转换和 `user/testbss.c` 下标告警。未添加空桩，未运行 QEMU、用户程序或评分，首次进入 U 态、exec 失败回滚和进程资源回收均待集成验证。
- 框架配合事项。现有 `exit_range` 可能遗留空中间表或在仅覆盖部分中层槽位时过早释放中层页表。因此本轮销毁路径按用户根槽位完整扫描，也处理 `get_pte` 半途失败留下的中间表。未来 `do_exit` 可在切回启动页表并解除最后一个 mm 引用后使用此路径。`kallocated()` 当前恒为 0，SLOB 自身也保留部分容量，未打印“init check memory pass.”。评分脚本仍期待该输出和 `default_pmm_manager` 的显示名称，而当前为 `best_fit_pmm_manager`。注入测试通过外部符号调用 `exception_handler`，当前对象中的该符号为局部 `t`。这些问题未在本轮改动范围内。
- 与轮前快照逐文件比较，源码差异只有 `proc.c`，历史报告均为追加，stage2 日志保留。Lab4 参考文件校验和一致。未执行 Git 提交或推送。

## 2026-11-27 · Lab5 功能模块三与 Trap 测试符号

### 修改和接口约定

- `kern/process/proc.c` 新增 `do_fork`、`copy_mm`。各种创建路径都分配独立内核栈。无用户 mm 的线程沿用启动页表。指定 `CLONE_VM` 时共享 mm 并增加引用，`pgdir` 保存根表物理地址。普通用户 fork 创建独立 mm 和根表，复制映射后执行本 hart 的 `fence.i`。沿用 `copy_thread` 给子进程设置 `a0=0`，复制的是用户 ecall 已前移的 EPC。父进程获得子 PID。
- `do_fork` 在本地中断保护下重新确认进程上限，再分配 PID、加入哈希、调用 `set_links` 和 `wakeup_proc`。进程计数由 `set_links` 更新一次。失败按资源取得的逆序回收。若发布前触及上限，撤销子进程持有的 mm 引用，仅当引用归零才销毁 mm。页表或 VMA 复制失败时用现有 `destroy_user_mm` 回收未发布目标，覆盖 `get_pte` 可能遗留的中间表，同时保留父 mm 和启动页表的共享内核映射。
- `kern/mm/vmm.c` 新增 `dup_mmap`。遍历已排序的源 VMA，以原范围和权限创建目标 VMA，再逐段调用 `copy_range(..., 0)`。源 mm 由框架锁串行保护，锁竞争时允许调度。这是协作使用的 mm 锁，目标尚未发布。每个错误分支都释放源锁并把原错误码返回给负责清理目标的调用者。
- `kern/mm/pmm.c` 新增 `copy_range`。以只读方式查询源页表，跨过缺失的 2 MiB 叶表区间和无效叶项，保留未分配空洞。普通复制为每个有效用户叶分配新物理页并复制内容，保留 U/R/W/X 及 A/D 位，清除目标非叶项的保留 U 位。页安装失败时释放尚未交付的新页。显式 `share=true` 使用同一物理页，通过 `page_insert` 持有额外映射引用，保留原读写权限。当前普通 fork 固定传入 false，`CLONE_VM` 直接共享整个 mm，两条路径均未实现 COW。
- `kern/trap/trap.c` 给原 `exception_handler` 增加同签名声明并去掉定义的 `static`，函数体逐字节一致。原测试文件通过外部符号调用它。

### 验证命令与结果

以下命令在目标目录使用原编译参数。日志记录了原测试对象从 Trap 编译命令派生的完整 GCC 参数，以及静态检查、符号表和完整构建输出。

```bash
work=/tmp/lab5-stage4.8r93JC
make V= OBJDIR="$work/obj" BINDIR="$work/bin" \
  "$work/obj"/kern/{process/proc,mm/vmm,mm/pmm,trap/trap}.o
riscv64-unknown-elf-nm -g --defined-only \
  "$work/obj"/kern/{process/proc,mm/vmm,mm/pmm,trap/trap}.o
riscv64-unknown-elf-ld -m elf64lriscv -r -o "$work/trap-test.o" \
  "$work/test_lab5.o" "$work/obj/kern/trap/trap.o"
riscv64-unknown-elf-nm "$work/test_lab5.o" "$work/trap-test.o"
riscv64-unknown-elf-objdump -dr -j .text.do_fork "$work/obj/kern/process/proc.o"
(cd "$work/build" && make -k)
```

- 四个指定对象和原版 `tools/test_lab5.c` 对象均成功编译。可重定位链接退出码为 0，原测试对象中的 `U exception_handler` 在合并对象中成为全局 `T exception_handler`。这验证了外部引用的解析。
- 源码检验和反汇编核对了创建的三条 mm 路径、父子返回现场、PID/进程树发布顺序、内存权限、空洞边界和失败清理。未在运行态注入分配失败或执行用户 fork，父子内存隔离尚待动态验证。
- 临时副本中的一次完整 `make -k` 到达内核链接，退出码为 2。仅余 `do_exit`、`do_yield`、`do_kill` 未定义，未添加空桩。未运行 QEMU、用户测试或评分。
- 下一阶段的 `do_exit` 须先脱离当前用户页表、按 mm 引用计数回收最后一个地址空间，再发布退出码和 ZOMBIE，转交孤儿并唤醒 `WT_CHILD` 的等待者。`do_wait` 最终回收子进程内核栈和 PCB。
- 与本轮快照逐文件比较，源码仅改动四个授权文件。已有实现及标记保留，Trap 函数体一致，历史日志保留，提示词和进度仅追加。本轮未修改 Lab4、测试、构建或评分文件，未提交或推送。

## 2026-11-28 · Lab5 模块四与普通 fork 集成基线

### 实现与核对

仅修改 `kern/process/proc.c`。`do_exit` 禁止 idle/init 进入普通退出。持有本地中断保护时先切换到启动根页表并执行 TLB 同步，再清除当前 PCB 的用户 mm 和旧根表引用。只在最后一个 mm 所有者离开时调用已有 `destroy_user_mm`，用户叶页由每个映射的 Page 引用计数决定是否释放。发布退出码和 ZOMBIE，与父进程的 `WT_CHILD` 唤醒、孤儿转交同处临界区。转交保持子链表两个方向的链接，已为僵尸的孤儿会唤醒 init。随后调度，内核栈和 PCB 由等待者回收。

`do_yield` 设置 `need_resched` 并返回 0，由用户 Trap 返回路径触发调度。`do_kill` 在本地中断保护下查找和标记目标，拒绝无效 PID、idle、init，返回 `-E_INVAL`，对已经请求退出或已为僵尸的目标返回 `-E_KILLED`。可中断的睡眠目标被唤醒，实际退出发生在目标上下文中。对 `do_wait` 的唯一修改是醒来发现 `PF_EXITING` 时由目标调用 `do_exit(-E_KILLED)`，使这条路径也适用于内核等待者。原等待检查、摘除和回收顺序保留。`init_main` 沿用上一轮的回收后睡眠控制流。

### 构建和默认运行

- 检查 QEMU 和 GDB 进程时未见已有实例。沙箱的 `ss` 无法打开 netlink，后续 Python 本地套接字探针也返回 `EPERM`。未终止任何无关进程。
- 原目录执行 `make clean`、`make`，退出码均为 0。已生成 `bin/kernel` 和 `bin/ucore.img`，保留既有的 `kmalloc.c` 指针转换和 `testbss.c` 下标告警。完整输出见 `report/stage5-build.log`。
- `make qemu` 启动默认 `hello`，串口出现 `kernel_execve: pid = 2, name = "hello".`、`I am process 2.`、`hello pass.` 和 `all user-mode processes have quit.`。用户态输出和 PID 证明成功进入 U 态并完成系统调用，init 的完成标记出现在等待回收之后。观察程序收到标记后发送 Ctrl-A x 手动退出 QEMU，`make qemu` 退出码为 0。init 和 idle 按设计继续运行。见 `report/stage5-qemu.log`。
- 另在独立副本执行 `make build-waitkill` 和 `make qemu`，均退出 0。`waitkill` 未列入 13 个评分程序，补测覆盖了杀醒等待中的父进程，以及孤儿转交后的回收。串口依次出现 `wait child 1.`、`kill parent ok.`、`kill child1 ok.`、`all user-mode processes have quit.`，随后手动结束观察。见 `report/stage5-waitkill.log`。

### 原始评分与诊断

评分从相同源码的隔离副本运行，使用 Makefile 的原始 grade 规则，生成并注入另一个临时目录。原工作区镜像保持默认 `hello`，进程对象的重定位和镜像 SHA-256 均已核对。

1. 沙箱内运行 `make grade GRADE_TMP=<临时目录>`，所有 13 个程序均报告无串口，脚本打印 0/120，`make grade` 退出 2。本地 TCP 不能在该沙箱创建，因此该分值不能作为运行结果。见 `report/stage5-grade.log`。
2. 允许本地 TCP 后，以原配置重试。首项 `badsegment` 的串口已有三项注入测试通过、用户进程退出和持续的 `100 ticks`。评分 GDB 一直等待 `readline` 断点。逐对象确认该 Trap 对象没有 `End of Test.`，Makefile 的 `build-*` 递归调用携带新的 `DEFS+=`，原评分传入的 `DEBUG_GRADE` 未进入 Trap 编译。保留证据后，仅终止了本轮拥有的评分进程树，退出码 143。见 `report/stage5-grade-retry.log`。
3. 继续使用未修改的评分规则、脚本和测试，执行 `timeout 90s make grade GRADE_TMP=<另一临时目录> CC='riscv64-unknown-elf-gcc -DDEBUG_GRADE'`。确认 Trap 对象启用了原有的评分终止分支，13 项均跑完。脚本总分 35/130，`make grade` 退出 2，时限未触发。完整得分与错误文本在 `report/stage5-grade-debug.log`，各项串口及原始重试串口在 `report/stage5-grade-serial.log`。

| 评分检查 | 程序 | 实际结果 |
| --- | --- | --- |
| check result | faultread、faultreadkernel、hello、testbss、yield | OK |
| check result | badsegment、divzero、softint、pgdir、badarg、exit、spin、forktest | WRONG，仅缺 `init check memory pass.` |
| check output | 全部 13 项 | WRONG，仅缺 `memory management: default_pmm_manager` |

串口保留 `waitpid 3 ok.`、`exit pass.`、`kill returns 0`、`wait returns 0`、`spin may pass.` 和 `forktest pass.`，所以没有再单独重复运行这三项。启动日志显示当前算法名为 `best_fit_pmm_manager`。SLOB 小块释放会合并并保留分配器页，`kallocated()` 恒为 0。当前没有覆盖全资源的有效泄漏检测依据，因此未打印内存检查通过。另发现 `user/libs/syscall.c` 的 `ret` 声明为 `int`，汇编却用 `sd a0, %0` 作八字节写入，存在写出该 C 对象的风险。本轮已完成的串口用例未复现可归因于此的失败，未修改该文件。

静态检查及真实串口断言见 `report/stage5-checks.log`。共享 mm 的最后引用、异常分配失败的清理等已做静态核对，尚未逐项动态验证。COW、双重 GDB 和指导书扩展分析仍待后续。本轮未修改其他源码、测试、注入程序、Makefile 或评分脚本，未提交或推送。

## 2026-11-28 · 普通 fork 基线修复与复评

### 修改

- `kern/mm/default_pmm.c` 仅将注册结构的诊断名称改为 `default_pmm_manager`，公开符号和 Best-Fit 分配算法均一致。
- `kern/mm/kmalloc.c` 和 `kmalloc.h` 记录活跃分配容量与小对象池占用页数。`kallocated()` 对小对象计入块头和按单元取整后的容量，对大对象计入实际页阶容量。内部大块记录占用小对象池，但不会另计为外部对象。成功分配增加计数，释放对称扣减，NULL 释放和拒绝的申请不改变活跃计数。小对象池保留的页面单独计数，更新与分配器操作同受本地中断保护。新增统计不申请内存。同步处理了页阶取整不足、接近一页的合法小对象触发断言及释放地址的指针类型。
- `kern/process/proc.c` 在 init 创建首个子进程前和最后一个子进程回收后采样。检查只剩 idle 和 init、子链为空、活跃容量回到基线，以及 `物理空闲页 + 小对象池保留页` 守恒。物理页统计覆盖直接分配的用户数据页、页表与内核栈，活跃容量覆盖 PCB、VMA、mm 等对象。只有通过才打印内存检查成功。本轮未改退出及等待清理路径。聚合计数无法证明每个具体分配的身份或排除相互抵消的错误。
- `user/libs/syscall.c` 使用 XLEN 宽的寄存器操作数，`a0` 为可读写参数，`a1–a5` 为输入，未使用参数显式为零。内存影响通过 memory clobber 描述。公开函数签名和编号保持原样，移除变参读取和向四字节对象写入八字节的指令。反汇编确认返回值按有符号 int 收窄。

### 验证

- 原工程 `make clean` 和 `make` 均退出 0。默认 `make qemu` 观察到 `hello pass.`、进程回收与内存检查成功，活跃 576→576 字节、池 2→2 页、空闲 31563→31563 页。随后用 Ctrl-A x 手动结束，`make qemu` 退出 0。仍有既有 `user/testbss.c` 越界警告。见 `stage6-build.log` 和 `stage6-qemu.log`。
- 在独立临时源码副本中增加诊断断言后，用同一 Makefile 编译和运行 QEMU。实测 23 字节小对象计入 48 字节，同一块释放后可复用，不增长池容量。接近一页的小块和 4097 字节大块分别计入一页和两页，后者成功写满请求长度。覆盖零长度、超限请求、NULL 释放、计数恢复与物理页对账。构建和 QEMU 命令均退出 0，QEMU 手动结束。诊断未写入原工程，未修改课程测试。见 `stage6-allocator.log`。
- 上轮普通 `make grade` 在受限沙箱下因本地 TCP 不可用得到 0/120。放开 TCP 后，评分传入的 `DEFS+=-DDEBUG_GRADE` 又被 `build-*` 的递归 `DEFS+=-DTEST=...` 覆盖。Trap 对象和持续的 tick 串口提供了证据，原配置停在首项的 GDB 断点等待。本轮未重复这两次已定位的失败。通过权限机制开放本地 TCP 后，在独立源码副本中运行 `timeout 90s make grade GRADE_TMP=<独立目录> CC='riscv64-unknown-elf-gcc -DDEBUG_GRADE'`。评分规则、注入和课程测试源码均未修改。各项串口有原有评分终止标记，确认该宏生效。
- 13 项（badsegment、divzero、softint、faultread、faultreadkernel、hello、testbss、pgdir、yield、badarg、exit、spin、forktest）的程序检查与公共输出检查均为 OK。总分 130/130，评分命令退出 0。exit 和 spin 回收后，活跃 576→576 字节、池 2→2 页、空闲 31563→31563 页。forktest 活跃 576→576 字节、池 2→4 页、空闲 31563→31561 页，净变化完全对应小对象池留存。未重复运行评分已覆盖的程序。详见 `stage6-grade.log` 和 `stage6-grade-serial.log`。
- 原目录最终保留无 DEBUG_GRADE、默认启动 hello 的 `bin/kernel` 和 `bin/ucore.img`。评分临时目录已由原规则清理，13 项串口已另存。对照修改前快照仅五个授权源码有变化，旧日志保留。源码差异见 `stage6-source.diff`，补充检查见 `stage6-checks.log`。未执行 Git 提交或推送。
- 共享 mm 最后引用、分配失败注入等仍未专项动态验证。COW、双重 GDB 与指导书扩展分析待后续。

## 2026-11-28 · Lab5 COW Challenge 第一轮

确认用户备份 `/home/student/oslab/lab5-ordinary-fork-20261128-104915.tar.gz` 存在。解包到临时目录后，`kern/` 和 `user/` 与本轮修改前快照逐文件一致。备份校验和保存在 `cow-checks.log`。

默认配置继续立即复制。启用 `LAB5_COW` 后，私有可写用户映射通过 RSW 位 8 转成只读 COW，父子拥有不同 mm 和相同物理页引用；原本只读的叶继续保持只读。合法 U 态写缺页按 Page 引用数拆分或原地恢复，成功后重试原指令。`do_wait` 在写回前准备所有目标页，`copy_to_user` 使用同一助手。未修改分配器、资源统计、课程测试、评分规则或 Makefile。设计与所有权说明见 `cow-design.md`。

### 构建、评分与实际运行

1. 实际工程 `make clean`、`make` 退出 0，默认 `make qemu` 启动 hello 并完成资源检查。观察到完成标记后以 Ctrl-A x 手动结束，退出 0。见 `cow-ordinary-build.log` 和 `cow-ordinary-qemu.log`。
2. 分别在独立的干净源码副本中执行 `timeout 90s make grade GRADE_TMP=<独立目录> CC='riscv64-unknown-elf-gcc -DDEBUG_GRADE'` 和 `timeout 90s make grade GRADE_TMP=<另一独立目录> CC='riscv64-unknown-elf-gcc -DDEBUG_GRADE -DLAB5_COW'`，以本地 TCP 权限运行 QEMU/GDB。两个配置各跑完 13 项，程序和公共检查均为 OK，均 130/130、退出 0。未触发超时。评分串口各 13 份均包含内存回收通过及评分终止标记。见 `cow-ordinary-grade.log`、`cow-grade.log` 及对应的 `*-serial.log`。
3. 另一干净副本执行 `make build-cowtest CC='riscv64-unknown-elf-gcc -DLAB5_COW -DLAB5_COW_DIAG'`，构建退出 0。随后 `make qemu` 选择 cowtest，观察到双向隔离、重复 fork、栈写入、wait 跨页写回、只读拒绝以及回收成功，手动结束，退出 0。诊断显示相同 PA 的 Page 引用达到 3，写入后才分离，单引用页 PA 保持不变。日志为 `cow-test.log`，匹配具体 VA、PA 和引用数的自动检查在 `cow-checks.log`。
4. 原工程保留无 LAB5_COW、无 DEBUG_GRADE 的默认 hello 镜像。诊断宏只用于独立测试副本。分配失败、共享 mm 生命周期未做专项动态测试，双重 GDB 和 Dirty COW 错误模拟未执行。未提交或推送。

## 2026-11-28 · COW 故障注入与共享 mm 生命周期

已确认 `/home/student/oslab/lab5-cow-baseline-20261128-111251.tar.gz` 存在。解包到临时目录，修改前的 `kern/` 和 `user/` 对照一致，原备份保留。

本轮只新增测试代码。`kern/mm/cow_test.h` 定义受 `LAB5_COW_TEST` 控制的内部声明。`pmm.c` 在指定目标叶页表分配前增加可测试失败点，`vmm.c` 在指定 COW 数据页分配前增加可测试失败点，`proc.c` 在同一宏下提供注入条件和 init 启动前的独立自检。未发现需要修复的公共实现错误，未修改现有用户测试、评分规则、注入程序、Makefile、分配器或正式 ABI。

从独立干净副本执行 `make V= CC='riscv64-unknown-elf-gcc -DLAB5_COW -DLAB5_COW_TEST'` 后执行有界 `make qemu`。首次与复跑均观察到断言通过、随后默认 hello 完成。观察程序发送 Ctrl-A x 手动结束，两次 QEMU 启动命令退出均为 0。详见 `cow-boundary-test.log` 和 `cow-boundary-repeat.log`。

- 真实 `do_fork` 成功安装第一叶后，在第二根槽的叶页表分配前注入失败，已存在一份待销毁的中间页表。注入时 Page 引用为 2，`do_fork` 返回 `-E_NO_MEM` 后引用为 1，进程数及子链不变，活跃容量 1072 字节、调整后空闲 31542 页均和调用前一致。父映射正常恢复写权限，读取原值 11 后写入 17。
- 两个独立 mm 共享同一 COW PA，向真实恢复函数注入数据页分配失败，恰命中一次，返回 `-E_NO_MEM`，两侧 PTE、引用 2、数据 17 与空闲数保持。销毁第二个 mm 后，保留注入开关并重试。原 PA 在引用为 1 时恢复写权限，注入命中数仍为 1。
- CLONE_VM 的两个内核线程共享同一个 mm、根表和实际用户 VA，内核栈不同。子线程把映射的值从 37 改为 41 后退出；幸存者的 mm 引用由 2 降为 1，仍读到 41 并写入 43。Page 引用始终为 1。最后一个持有者经正常退出，init 通过 wait 收到 29 并回收。自检开始和结束时活跃容量 576→576，调整后空闲 31551→31551，子进程已脱离哈希和进程树。构造用户 mm 的物理页账目确认包含七页。

原工程重新执行 `make clean && make`，独立副本执行 `make CC='riscv64-unknown-elf-gcc -DLAB5_COW'`，两种无测试宏配置均构建成功并启动 hello 到回收成功。符号表确认两者均无测试函数，原工程保留普通 fork、默认 hello 镜像。未重复运行两套原评分。源码范围和动态证据复核见 `cow-boundary-checks.log`。

本轮验证的是恢复函数的 OOM 返回，以及一个具体的 fork 部分失败点。未动态执行真实 U 态 Trap 在注入 OOM 后的终止路径、其他分配点或跨页写回的中途失败。Dirty COW 教学模拟和双重 GDB 未执行。未提交或推送。

## 2026-11-28 · Dirty COW 分析和隔离对照

对照上一轮两份日志和实际断言，分别确认了 COW 恢复函数的 OOM 返回、第二根槽叶表分配失败后的 fork 回滚，以及 CLONE_VM 独立内核栈和同 mm 生命周期。用户态 Trap 在 OOM 后的终止、其他分配点及跨页写回中途失败仍未动态验证。

读取 Dirty COW 原始介绍及 Ubuntu 公告，通过 GitHub 的纯文本上游补丁核对 2016 年 Linux 修复。原站的 git.kernel.org 补丁链接访问返回 403。分析说明 GUP 写意图、COW 状态与当前 PTE 验证的关系，以及本 Lab5 缺少的文件后备、页固定和竞态接口。所有来源与源码定位见 `dirty-cow-analysis.md`。

- `python3 tools/cow_invariant_model.py` 退出 0。独立状态模型检测到错误观测中的共享值污染，正确模式分离映射、拒绝逻辑只读写入，并核对归零的模型引用。坏状态是输入数据，未加入可在 ucore 内核绕过 COW 的错误写入实现。
- 干净临时副本执行 `make build-cowtest CC='riscv64-unknown-elf-gcc -DLAB5_COW -DLAB5_COW_DIAG'`，退出 0。通过 `make qemu` 重新验证了物理页共享、分离、单引用恢复、两页内核写回、只读拒绝和回收。观察到完成标记后通过 Ctrl-A x 手动结束，启动命令退出 0。见 `dirty-cow-correct.log`。
- 另一干净副本执行 `make CC='riscv64-unknown-elf-gcc -DLAB5_COW'`，构建退出 0。默认 hello 通过后手动结束，命令退出 0。普通和仅 COW 镜像均未检出模型字符串、模型入口及故障注入符号。原工程仍保留普通默认镜像，两份二进制摘要与轮前一致。见 `dirty-cow-isolation.log`。
- 除新增 Python 模型和报告外，原工程无源码改动。历史日志保留，未重跑整套评分，未执行 Linux 漏洞复现、双重 GDB、程序预加载题或 Git 提交推送。

## 2026-11-28 · Challenge 2 与双重 GDB 实测记录

### Challenge 2 · 用户程序如何预加载

1. **构建时嵌入完整用户 ELF。** Makefile 先用 `tools/user.ld` 将每个用户程序与用户库及公共库链接成独立的 `obj/__user_*.out`。随后内核链接命令用 `--format=binary $(USER_BINS)` 将这些 ELF 当作原始字节嵌入 `bin/kernel` 的数据区。链接器生成 `_binary_obj___user_<name>_out_start`、`_end` 和 `_size` 符号，内核可据此定位嵌入的字节范围。`objcopy --strip-all -O binary` 再从内核 ELF 生成平坦的 `bin/ucore.img`。核对当前产物，`hello` 的 41,920 字节与镜像从偏移 `0x41388` 开始的对应范围逐字节一致。 [Makefile](../Makefile#L120) · [内核链接布局](../tools/kernel.ld)
2. **QEMU 初始化时进入客体物理内存。** `make qemu` 和 `make debug` 通过 `-device loader,file=bin/ucore.img,addr=0x80200000` 将平坦镜像装入客体物理内存。嵌入其中的用户 ELF 字节此时已随内核镜像进入 RAM，在客体内核启动执行前即可作为镜像的一部分访问。按当前镜像偏移换算，`hello` 的完整 ELF 位于客体物理地址范围 `[0x80241388, 0x8024b748)`。这一步仍未创建用户页表、用户栈或用户态映射。 [QEMU 启动规则](../Makefile#L217)
3. **进程运行时装入其用户虚拟地址空间。** `user_main()` 默认选择 `hello`，使用 `build-<程序>` 时按 `TEST`、`TESTSTART` 和 `TESTSIZE` 选用本次测试程序。`kernel_execve()` 将内存中的 ELF 指针和字节数交给 `do_execve()`，后者调用 `load_icode()`。加载器检查文件头和程序头，创建新地址空间，为 `PT_LOAD` 段分配用户页，根据段标志设置权限，复制 `p_filesz` 的内容并保留 `p_memsz` 多出部分的零值，同时准备用户栈。`do_execve()` 激活新页表，设置 Trap frame 的用户入口和栈指针。`kernel_execve()` 经 `forkrets` 与 `sret` 进入 U 态。当前 `hello` ELF 的加载段从用户 VA `0x800020` 开始，ELF 入口为 `0x800074`。 [用户程序选择](../kern/process/proc.c#L978) · [ELF 装载](../kern/process/proc.c#L555) · [执行入口](../kern/process/proc.c#L918)

常见操作系统通过文件路径定位可执行文件，再从文件系统读取 ELF 或按需建立文件后备映射，程序可以独立安装和更新。Lab5 将测试程序嵌入镜像，启动首个用户进程时直接从已有的可信内存范围取字节。这样可以在用户态加载路径尚未接入文件系统的阶段独立测试进程创建、页表和 Trap，代价是改变内嵌程序需重新生成镜像。

### 双重 GDB · 一次 getpid 的 U/S/U 往返

- **A** 运行 QEMU，是客体串口和虚拟机一侧。项目的 `make debug` 在启动时暂停客体并打开 GDB stub。
- **B** 是调试 QEMU 进程的宿主侧 GDB，查看 QEMU 的 C 函数、宿主调用栈及它维护的 RISC-V CPU 状态。
- **C** 是通过 QEMU GDB stub 调试 RISC-V 客体的 GDB，查看 ucore 与用户程序的指令、寄存器及 Trap frame。B 和 C 分别观察模拟器实现和客体执行状态。

| 顺序 | 观察位置 | 本次实测 |
| --- | --- | --- |
| 1 | C，U 态用户程序 | 停在 `0x800040`，指令为 `ecall`，`a0=18`，即 `SYS_getpid`。 |
| 2 | B，QEMU 异常入口 | 命中 `riscv_raise_exception`，`exception=8`、`env->priv=0`、`env->pc=0x800040`。从 U 态发出的 ecall 异常被 QEMU 捕获，`bt 4` 包含 `helper_raise_exception` 和 `code_gen_buffer`。 |
| 3 | C，S 态内核分发 | 命中 `syscall()`，Trap frame 中 `cause=0x8`、`epc=0x800044`、保存的 `a0=18`。异常处理在调用分发器前已将保存的 EPC 前移 4 字节。 |
| 4 | B，QEMU 返回辅助函数 | 命中 `helper_sret`，`env->priv=1`、`env->sepc=0x800044`、`SPP=0`。执行返回动作前处于 S 态，保存的返回特权级为 U 态。 |
| 5 | C，回到 U 态用户程序 | 停在 `0x800044`，`a0=2`。getpid 的结果已经由内核写回 Trap frame 并在恢复现场时装回寄存器。 |

`bt 4` 是 GDB 的回溯指令，显示至多四个宿主调用栈帧。TCG 将客体指令块翻译为宿主机器码，将生成结果放入代码缓冲区并从该处执行。此次翻译块调用异常辅助函数，返回地址落在该缓冲区内，因此 B 的栈回溯出现 `code_gen_buffer`，对应正在运行的 TCG 生成代码。当前工作区的 `hello` 反汇编也确认 `sys_getpid` 在 `0x800040` 执行 `ecall`，下一条 `0x800044` 为 `sext.w a0,a0`。表中寄存器和断点取自用户提供的实测记录，本轮以源码和现有 ELF 作静态核对。 [系统调用分发](../kern/syscall/syscall.c) · [异常处理](../kern/trap/trap.c) · [恢复现场](../kern/trap/trapentry.S)

### 归档与提交前检查

工作区未找到本次双重 GDB 的截图。待从 Mac 或原保存位置归档五个证据画面，可使用包含多个观察点的原始截图。

- C 的 `0x800040` ecall 与 `a0=18`。
- B 的 `riscv_raise_exception`、三个实测字段与 `bt 4`。
- C 的 `syscall()` 与 Trap frame 字段。
- B 的 `helper_sret`、`sepc` 和 SPP。
- C 返回后的 `0x800044` 与 `a0=2`。

提交前将实际截图链接补入报告，核对最终提交包包含本报告、COW 与 Dirty COW 分析和所需日志。既有普通模式与 COW 模式评分日志均有 130/130 记录。用户态 Trap 的 OOM 终止等未覆盖项继续保留在 COW 设计文档中。双重 GDB 和 Challenge 2 的文字部分已完成，前文的待办属于当时的阶段记录。本轮只追加 Markdown，未重新运行双重 GDB、未修改源码或构建产物、未提交或推送 Git。

## 2026-11-28 · 正式报告和提交前检查

工作区原有阶段进度、设计和分析文档，本轮新建 [正式报告](report.md)，汇总四个基础模块、两个 Challenge、双重 GDB、实际评分配置、资源验证和未覆盖范围。完整新提示词已追加到 [提示词与规格](prompt.md)。

收到并检查了五个 GDB 观察点。01、03 是实际终端摘录，02、04、05 是原始 PNG。04 的截图保留特权级、sepc 和 SPP 字段，断点名称以实测文字记录为依据。正式报告逐项链接到原始文件。本节更新上轮的截图待归档状态，五个观察点均已归档。

已逐一检查报告目录中 Markdown 的相对链接、Markdown 标题片段与源码行号，全部指向现有内容。核对两份 130/130 日志均有 13 项程序结果与 13 项公共检查通过、命令退出 0。签名检查定位了 11 处 Lab5 YOUR CODE，待确认本组模块分工、成员姓名与学号；Lab4 分工未转作 Lab5 的署名。未发现正式提交包，仍待按课程要求打包并上传。本轮未修改源码、证据、历史日志或构建产物，未重新评分或推送。

## 2026-11-28 · 提交前署名与 ZIP 备份

按小组确认的 Lab5 分工更新正式报告及 11 处实验署名。模块一、二为母焯行（2513960），分别 2 处、4 处。模块三为罗熙媛（2514039），4 处。模块四为谢北宸（2513513），1 处。源码逐字节对照仅允许相应注释中的 YOUR CODE 换为学号。

ZIP 备份在工作目录外生成。包含完整源码、构建与评分脚本、报告、原始 GDB 证据和历史日志。排除本地构建目录及会话元数据。按 ZIP 文件清单与解压结果核对内容和报告相对链接。本次未重新构建或评分。

当前工作目录无有效 Git 仓库元数据。已有 Lab1 和 Lab2 工作副本的 origin 均指向小组的 dbxxx-ac/ucore-riscv64-labs。只读远端查询显示已有 lab1、lab2、lab3、lab4 和 main，尚无 lab5。按既有分支命名，Lab5 提交拟用同仓库的 lab5 分支。未创建分支，未提交、上传或推送。

## 2026-11-28 · 合入评分构建修复与最终 ZIP

与临时副本的 Makefile.verified 对照后，正式 Makefile 仅添加两行。grade 目标导出 LAB5_GRADE_BUILD=1，CFLAGS 据此加入 DEBUG_GRADE。合入后文件与已验证版本逐字节一致，原 build-%、脚本、测试和内核源码保持原样。

保留并归档原包验证日志。原 ZIP 默认评分超时，退出 124，首次修改 build-% 参数传递仍超时。原 ZIP 显式传 DEBUG_GRADE 时普通和 COW 均 130/130。两行修复在已验证副本的默认评分为 130/130，退出 0。 [原包默认超时](final-verification/grade-plain.log) · [原包普通](final-verification/grade-ordinary.log) · [原包 COW](final-verification/grade-cow.log) · [首次尝试](final-verification/grade-plain-fixed.log) · [两行修复后默认评分](final-verification/grade-plain-env-fix.log)

独立正式工程快照以 CC 仅传 LAB5_COW 运行有时限的 COW 复评，独立 GRADE_TMP 隔离评分目录。13 项程序和公共输出检查均通过，130/130，退出 0。13 份串口有评分终止和资源回收通过标记。另一个干净快照的普通构建退出 0，49 条编译命令均无 DEBUG_GRADE 或 LAB5_COW。 [复评命令和输出](final-verification/grade-cow-postfix.log) · [逐项串口](final-verification/grade-cow-postfix-serial.log) · [普通构建](final-verification/build-default.log)

新版 ZIP 使用不同文件名，保留原验证包。核对内容覆盖正式报告、提示词、进度、原有 COW 与 Dirty COW 证据、五份 GDB 证据和本轮复评日志，并排除本地构建及 Git 等元数据。未提交或推送。
