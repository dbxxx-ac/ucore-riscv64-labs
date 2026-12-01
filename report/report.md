# Lab5 实验报告

## 小组成员与分工

| 成员 | 学号 | Lab5 分工 |
| --- | --- | --- |
| 母焯行 | 2513960 | 模块一，用户系统调用与 Trap。模块二，进程初始化、装载与等待。 |
| 罗熙媛 | 2514039 | 模块三，复制进程。 |
| 谢北宸 | 2513513 | 模块四，退出、让出与终止。 |

## 实验结果

完成四个基础模块、两个 Challenge 和双重 GDB 记录。默认构建使用普通 fork，启动 hello。启用 `LAB5_COW` 后才使用写时复制。评分构建修复后，临时验证副本的默认评分与正式工程快照的 COW 复评各完成 13 项，均为 **130/130，退出码 0**。现有工作区仍保留普通模式镜像。 [修复后默认评分](final-verification/grade-plain-env-fix.log) · [修复后 COW 复评](final-verification/grade-cow-postfix.log) · [默认启动串口](cow-ordinary-qemu.log)

## 四个基础模块

| 模块 | 实现和验证依据 |
| --- | --- |
| 一 · 用户系统调用与 Trap | `SAVE_ALL` 和恢复路径区分 U/S 态栈并保存现场。用户 `ecall` 在分发前只前移一次 EPC，系统调用从 `a0` 取编号、从 `a1–a5` 取参数，返回值写回 `a0`。非法编号返回 `-E_INVAL`，时钟以 `need_resched` 请求调度，`print_pgdir` 遍历 Sv39 叶映射。双重 GDB 实测验证 getpid 往返。 [Trap 汇编](../kern/trap/trapentry.S) · [Trap 处理](../kern/trap/trap.c) · [系统调用](../kern/syscall/syscall.c) · [页表诊断](../kern/mm/pmm.c) |
| 二 · 进程初始化、装载与等待 | 创建 idle、init 和首个用户进程。ELF 加载验证边界，按段权限建表，准备用户栈及 Trap frame。首次进入 U 态使用 `forkrets` 与 `sret`。`do_wait` 校验写回缓冲区、等待并回收僵尸进程的内核栈和 PCB。 [进程实现](../kern/process/proc.c) · [默认启动串口](cow-ordinary-qemu.log) |
| 三 · 复制进程 | 普通 fork 用 `dup_mmap` 和 `copy_range` 复制 VMA 与数据页，并给子进程建立独立内核栈和返回现场。父进程收到子 PID，子进程在已前移的 EPC 继续并返回 0。`CLONE_VM` 共享 mm，仍分别使用内核栈。 [VMA 复制](../kern/mm/vmm.c) · [页复制](../kern/mm/pmm.c) · [fork 和共享 mm 专测](cow-boundary-test.log) |
| 四 · 退出、让出、终止 | `do_exit` 切走旧页表，按 mm 引用回收地址空间，发布僵尸状态、转交孤儿并唤醒等待者。`do_yield` 设置重调度标志，`do_kill` 通过标记和唤醒使目标在自身上下文退出。`exit`、`spin`、`forktest` 由评分覆盖，额外 `waitkill` 覆盖等待中的进程被终止及孤儿转交。 [COW 评分串口](cow-grade-serial.log) · [waitkill 串口](stage5-waitkill.log) |

前置适配包括保留 Lab5 接口的 Best-Fit 物理页分配器、页映射引用计数、时钟驱动的调度与 RV64 上下文切换。分阶段操作、原始检查命令和早期失败结果均在进度与日志中保留。 [阶段进度](progress.md) · [Best-Fit 实现](../kern/mm/default_pmm.c) · [调度](../kern/schedule/sched.c) · [切换汇编](../kern/process/switch.S)

## Challenge 1 · Copy-on-Write

启用 `LAB5_COW` 时，fork 为子进程建立独立 mm 和页表。原本可写的私有页在父子页表中清除 W、设置 `PTE_COW` 并共享 PA。再次 fork 可增加同页引用；写缺页时，多引用页才复制，单引用页原地恢复写权限。真正只读页继续拒绝写入。内核写回经权限检查并逐页解除 COW。 [设计与状态转换](cow-design.md)

专测观察到 `0x803000` 的父子 PA 同为 `0x804c9000`，再次 fork 后 Page 引用升至 3，写入后才出现新 PA。单引用页恢复时 PA 不变。另验证了双向数据隔离、栈页 COW、`waitpid` 跨页写回、只读访问拒绝及退出回收。 [COW 专测串口](cow-test.log) · [PA 与引用复核](cow-checks.log)

边界自检仅在同时启用 `LAB5_COW` 和 `LAB5_COW_TEST` 时运行。实验证实 COW 恢复函数的 OOM 不破坏现存两份映射、第二个叶表分配失败后 fork 回滚、同一 mm 的两个持有者依次退出并在最后一次回收。仍未动态覆盖真实 U 态 Trap 收到 OOM 后的终止路径、其他分配点、跨页写回中途耗尽及 SMP 并发。 [边界自检](cow-boundary-test.log) · [复跑与配置隔离](cow-boundary-checks.log)

### Dirty COW 分析与教学对照

分析依据 2016 年 Linux 上游补丁，讨论 GUP 重试期间对写意图、COW 状态和当前 PTE 的验证。本实验独立 Python 模型以构造的错误状态展示共享内容污染，并对照正确模型。另在干净 QEMU 副本复跑真实 ucore 的正确路径，验证物理页分离、内核写回、只读拒绝和资源回收。教学模型未在内核执行错误写入，Linux 文件映射和竞态也未复现。 [Dirty COW 分析与原始来源](dirty-cow-analysis.md) · [模型输出](dirty-cow-model.log) · [真实 ucore 正确路径](dirty-cow-correct.log) · [隔离核对](dirty-cow-isolation.log)

## Challenge 2 · 用户程序预加载

1. **构建时。** 用户程序先由 `tools/user.ld` 链接为独立 ELF，例如 `obj/__user_hello.out`。内核链接器以 `--format=binary` 将完整用户 ELF 的字节作为数据嵌入 `bin/kernel`，产出相应的 `_start`、`_end` 与 `_size` 符号。`objcopy -O binary` 再生成平坦的 `bin/ucore.img`。现有 hello ELF 的 41,920 字节与镜像从偏移 `0x41388` 开始的对应范围逐字节一致。 [构建规则](../Makefile#L121) · [内核链接布局](../tools/kernel.ld)
2. **QEMU 加载时。** `-device loader,file=bin/ucore.img,addr=0x80200000` 将整个镜像放入客体物理 RAM。完整的 hello ELF 随镜像在客体内核开始执行前进入物理内存，当前范围为 `[0x80241388, 0x8024b748)`。此时还未建立该用户进程的虚拟映射或用户栈。 [QEMU 启动规则](../Makefile#L218)
3. **运行时。** `user_main()` 默认选 hello，也可按 `TEST`、`TESTSTART` 和 `TESTSIZE` 选择预嵌入的测试 ELF。`kernel_execve()` 把内存中的指针和大小传给 `do_execve()`，后者调用 `load_icode()` 分配用户页、按 `PT_LOAD` 段权限映射、复制文件内容并清零剩余内存；随后激活页表，以 ELF 入口和用户栈恢复现场进入 U 态。 [装载与进入用户态](../kern/process/proc.c#L555) · [程序选择](../kern/process/proc.c#L978)

常见操作系统通过路径从文件系统定位 ELF，可读取内容或按需建立文件后备映射。本实验把测试程序随镜像交付，首个用户进程无需文件系统即可启动，便于单独验证进程、地址空间和 Trap；更换预嵌入程序需要重新生成镜像。 [详细静态核对](progress.md#challenge-2--用户程序如何预加载)

## 双重 GDB · getpid 实测

A 运行 QEMU，负责虚拟机和客体串口。B 用宿主侧 GDB 调试 QEMU 进程。C 用 RISC-V GDB，经 QEMU GDB stub 观察客体内核、用户程序与寄存器。

| 顺序 | 实际观察 | 原始证据 |
| --- | --- | --- |
| 01 | C 在 U 态 `0x800040` 停于 `ecall`，`a0=18`，对应 getpid。 | [实际终端摘录](lab5-gdb-evidence/01-c-user-ecall.txt) |
| 02 | B 在 `riscv_raise_exception` 看到 `exception=8`、`env->priv=0`、`env->pc=0x800040`，并回溯四个宿主栈帧。 | [原始截图](lab5-gdb-evidence/02-b-qemu-ecall-backtrace.png) |
| 03 | C 到达 S 态 `syscall()`，Trap frame 为 `cause=0x8`、`epc=0x800044`、`a0=18`。处理程序已将保存的 EPC 前移 4 字节。 | [实际终端摘录](lab5-gdb-evidence/03-c-kernel-syscall.txt) |
| 04 | B 在返回辅助函数观察到 `env->priv=1`、`env->sepc=0x800044`、`SPP=0`。截图保留这三个字段，断点函数名依据实测文字记录为 `helper_sret`。 | [原始截图](lab5-gdb-evidence/04-b-qemu-sret.png) |
| 05 | C 返回 U 态 `0x800044`，当前指令为 `sext.w a0,a0`，`a0=2` 为返回的 PID。 | [原始截图](lab5-gdb-evidence/05-c-user-return.png) |

`bt 4` 显示至多四个宿主栈帧。截图依次记录 `riscv_raise_exception`、`helper_raise_exception`、`code_gen_buffer` 和 `cpu_tb_exec`。TCG 将客体指令块译成宿主机器码并存入代码缓冲区。生成的机器码调用异常辅助函数时，其宿主返回地址落在缓冲区内，因此回溯显示 `code_gen_buffer`。B 的 host 调用栈与 C 看到的客体 PC 是两套地址。 [完整文字记录](progress.md#双重-gdb--一次-getpid-的-usu-往返)

## 评分配置、资源与提示词

原评分脚本经 `DEFS` 传入的 `DEBUG_GRADE` 未能在原包的递归构建中稳定保留。合入的两行修复让 `grade` 导出 `LAB5_GRADE_BUILD=1`，编译时据此加入 `-DDEBUG_GRADE`。保留原 `build-%`、评分脚本、测试和内核源码。从干净快照执行普通 `make V=` 成功，49 条编译命令均无 `DEBUG_GRADE` 或 `LAB5_COW`。 [评分作用域](../Makefile#L267) · [编译选项](../Makefile#L40) · [普通构建日志](final-verification/build-default.log)

| 版本与配置 | 结果 | 原始证据 |
| --- | --- | --- |
| 原 ZIP，默认评分 | 超时，退出 124；日志停在 divzero，未形成总分 | [默认评分](final-verification/grade-plain.log) |
| 原 ZIP，显式传入 DEBUG_GRADE | 普通模式、COW 模式均 130/130，各退出 0 | [普通模式](final-verification/grade-ordinary.log) · [COW 模式](final-verification/grade-cow.log) |
| 首次临时修改 build-% 参数传递 | 仍超时，退出 124；该方案已撤回 | [首次修改](final-verification/grade-plain-fixed.log) |
| 两行修复，临时副本默认评分 | 未手动传入 DEBUG_GRADE，13 项全部通过，130/130，退出 0 | [默认评分](final-verification/grade-plain-env-fix.log) |
| 两行修复，正式工程独立快照，CC 仅传 LAB5_COW | 13 项全部通过，130/130，退出 0。13 份串口均有评分终止及内存回收通过标记 | [复评命令和输出](final-verification/grade-cow-postfix.log) · [逐项串口](final-verification/grade-cow-postfix-serial.log) |

正式工程快照的 COW 复评命令如下。正常构建与评分各用独立副本，原有普通/COW 评分日志和早期诊断仍保留。 [普通模式历史评分](cow-ordinary-grade.log) · [COW 模式历史评分](cow-grade.log) · [早期诊断](stage5-checks.log)

```bash
timeout --kill-after=5s 90s make grade \
  GRADE_TMP=/tmp/lab5-final-release.FsraC4/grade-cow-postfix-tree \
  CC='riscv64-unknown-elf-gcc -DLAB5_COW'
```

两种配置均覆盖 badsegment、divzero、softint、faultread、faultreadkernel、hello、testbss、pgdir、yield、badarg、exit、spin、forktest。评分校验的是课程断言和预期串口，COW 的物理页转换及故障回滚另有专测。 [普通模式逐项串口](cow-ordinary-grade-serial.log) · [COW 模式逐项串口](cow-grade-serial.log)

`init` 在创建子进程前和最后一个回收后对照进程状态、活跃分配容量，以及“物理空闲页 + SLOB 保留页”。默认 hello 和 COW 专测均记录活跃容量 576→576 字节、池 2→2 页、空闲页 31551→31551。回收检查允许小对象池持有可复用页，要求池增长与空闲页减少相抵。独立分配器试验覆盖小块、复用和 4097 字节大块。聚合计数能发现净资源差异，不能证明每个对象的身份或排除相互抵消的错误。 [资源检查实现](../kern/process/proc.c) · [分配器诊断](stage6-allocator.log) · [COW 边界统计](cow-boundary-checks.log)

实际提示词按阶段完整保存，包含 `PROMPT`、`RELY`、`GUARANTEE` 和 `SPECIFICATION`。报告结论与提示词要求的实现、验证和未覆盖项逐项对应。 [完整提示词与规格](prompt.md) · [历史进度](progress.md)

## 提交前核对

报告、四模块源码、两个 Challenge、五份 GDB 证据、提示词与规格、设计与分析、评分和资源日志均已在工作区清点。01 与 03 已按实际终端摘录归档，02、04、05 已按原始截图归档。新版提交备份为 lab5-final-submission-20261128.zip，归档源码、构建与评分脚本、报告、证据和历史日志。原验证包保留，正式上传待完成。

### Lab5 源码署名核对

以下 **11 处** Lab5 标记已按确认的分工填写学号。保留原有 `lab5 function1` 至 `lab5 function4` 标记与其余注释文字。

| 模块 | 已填写的源码标记 |
| --- | --- |
| 一 | [系统调用](../kern/syscall/syscall.c#L34)、[异常处理](../kern/trap/trap.c#L124) |
| 二 | [alloc_proc](../kern/process/proc.c#L109)、[kernel_thread](../kern/process/proc.c#L284)、[装载模块](../kern/process/proc.c#L382)、[首个用户进程](../kern/process/proc.c#L976) |
| 三 | [copy_mm](../kern/process/proc.c#L340)、[do_fork](../kern/process/proc.c#L770)、[dup_mmap](../kern/mm/vmm.c#L206)、[copy_range](../kern/mm/pmm.c#L392) |
| 四 | [进程退出与控制](../kern/process/proc.c#L825) |

提交备份已按原工程结构核对。正式提交时按课程要求上传指定格式的提交包。若采用 Makefile 的 `make handin`，其打包目标会先清理工作目录中的构建产物，建议在准备好的提交副本中执行，以便保留工作区默认镜像。 [打包规则](../Makefile#L291)
