# Lab6 实验报告 · 进程调度

| 项目 | 内容 |
|---|---|
| 课程 / 实验 | 操作系统 · Lab6 三个基础模块与 Challenge 1 |
| 姓名 / 学号 / 分工 | 母焯行（2513960）：模块一；罗熙媛（2514039）：模块二；谢北宸（2513513）：模块三与 Challenge 1。详见第 7 节。 |
| 实验记录日期与环境 | 2026-12-17 · Ubuntu 主机 oslabubuntu · RISC-V RV64 / QEMU 4.1.1 virt |
| 构建与调试 | GNU Make、SiFive GCC 10.2.0、GDB 10.1；工程根目录 `/home/student/oslab/lab6-work` |
| 默认运行方式 | `RR_scheduler` + `hello`；切换策略和插桩均使用独立副本 |

**主要结论。** 官方评分从 30/60 提升至 **60/60，退出码 0**。评分模式原先在第 100 个 tick 提前关机，调整为资源检查通过后关机，五个子进程得以完成计算、退出并由父进程回收。独立运行 Stride 时，优先级 5 的任务完成了优先级 1 约 3.92 倍的循环。Challenge 1 的 18 次对比实验中，RR 在两组入队顺序下的平均响应时间均最短。长任务先入队时，SJF 将整批任务的平均周转时间从 FIFO 的 867.81 ms 降至 423.76 ms，长任务 A 的首次响应时间则增加了 165.16 ms。

[最终官方评分](final-grade/grade.log)及[退出状态](final-grade/grade.status)记录基础模块验收结果。[独立 `priority` 串口](progress.md#L745)记录不同权重进程的运行情况，[Challenge 1 实验记录](challenge1/README.md)给出不同入队顺序下的调度指标。

## 1. 实验过程与规格索引

定稿时已逐项对照课程发放的《Lab6 实验指导书》中三个功能模块、Challenge 1 和实验报告要求。第 2 至 5 节依次回答各模块和扩展练习，第 6 节说明复现、调试过程与操作系统原理。实现与测试见[完整提示词](prompt.md)、[实验记录](progress.md)、[构建规则](../Makefile)、[测试注入器](../tools/inject.py)、[官方断言](../tools/test_lab6.c)及[评分脚本](../tools/grade.sh)。

本组先移植前序实验，接通时钟、进程生命周期和地址空间切换，再建立调度类与就绪队列。随后实现 RR 与 Stride，完成独立运行与官方集成验证，最后实现 FIFO、SJF 并进行对比实验。各轮提示词说明任务、依赖与改动范围，规格进一步约定接口、边界情况和验收方法。表中行号可在 `prompt.md` 中定位完整提示词及其 `[SPECIFICATION]`。

| 阶段 | 已执行的完整提示词 / 规格（prompt.md 行号） | 实现顺序及证据 |
|---|---|---|
| 前序移植 | [前 17 轮 L1–535](prompt.md#L1-L535) | 按依赖接通页分配、页表、普通 fork、堆统计、切换与陷阱、系统调用、进程创建和回收、ELF 与启动路径。[记录](progress.md#L1-L245) |
| 模块一 | [时钟 L284](prompt.md#L284) / [L300](prompt.md#L300)；[PCB L346](prompt.md#L346) / [L362](prompt.md#L362) | 先接入 tick 回调，再初始化调度字段，补齐 [proc_run 与 copy_thread](prompt.md#L375)。 |
| 模块二 | [框架与 RR L536](prompt.md#L536) / [L554](prompt.md#L554)；[多进程 L570](prompt.md#L570) / [L585](prompt.md#L585) | [默认启动](progress.md#L246)、[RR 基线](progress.md#L393)。 |
| 模块三 | [Stride L604](prompt.md#L604) / [L623](prompt.md#L623)；[对比 L639](prompt.md#L639) / [L657](prompt.md#L657) | [独立测试](progress.md#L553)，再在副本中切换策略运行 [priority](progress.md#L572)。 |
| 集成与修复 | [原版评分 L673](prompt.md#L673) / [L701](prompt.md#L701)；[修复 L709](prompt.md#L709) / [L737](prompt.md#L737) | 先定位首个失败点，再分别验证评分和普通启动。[补丁与命令](progress.md#L957) |
| Challenge 1 | [FIFO L744](prompt.md#L744) / [L768](prompt.md#L768)；[SJF L775](prompt.md#L775) / [L803](prompt.md#L803)；[统一测量 L810](prompt.md#L810) / [L834](prompt.md#L834) | 先验证单策略、回归默认 RR，再统一测量。见 [FIFO](progress.md#L1035)、[SJF](progress.md#L1091)、[对比](progress.md#L1358)。 |

前序移植按对象文件逐个编译，不能把编译成功等同于运行正确。例如创建进程路径移植时，循环索引改名误伤汇编助记符，产生 `fence.root_index`；[第一次编译退出 2](progress.md#L165)，恢复为 `fence.i` 后重编译成功。后续再以完整启动、用户程序等待与回收验证跨模块行为。

## 2. 模块一：调度框架和时钟

### 2.1 实际更新

[alloc_proc()](../kern/process/proc.c#L109) 先申请并清零 PCB，失败返回 `NULL`。沿用 `PROC_UNINIT`、PID −1、启动页表及进程链表和哈希链表的初始化。新增字段与[结构定义](../kern/process/proc.h)的关系如下：

| 字段 | 初始化 | 原因 |
|---|---|---|
| `rq`、`run_link` | `NULL`、`list_init` 自环 | 新 PCB 尚未入队，不能与全局进程表节点混用。 |
| `time_slice` | 0 | 由 RR 或 Stride 在首次入队时授予时间片。 |
| `lab6_run_pool` | `skew_heap_init` | 父、左、右指针均为空，等待插入斜堆。 |
| `lab6_stride`、`lab6_priority` | 0、1 | 初始累计值为零，默认权重非零。真实入队时还要考虑活跃任务的计数基准。 |

[时钟中断处理](../kern/trap/trap.c#L94)识别 S 态时钟后先预约下一次事件，再递增 `ticks`。只要 `current` 有效，每个 tick 都调用 `sched_class_proc_tick(current)`；`TICK_NUM=100` 只决定打印频率。本组 Lab5 的 `kern/trap/trap.c` 曾每 10 个全局 tick 直接置重调度标志。Lab6 改为按当前任务、当前策略记账，不以日志节拍或全局取模代替时间片。

### 2.2 六个框架问题

**① 五个回调分别做什么、何时调用？** [sched.h](../kern/schedule/sched.h) 用函数指针组织策略接口。[sched.c](../kern/schedule/sched.c) 通过同一组调用完成就绪队列操作，具体的链表、斜堆和选择规则由已绑定的调度类实现。切换策略时，框架沿用同一条时钟、唤醒和进程切换路径。

| 回调 | 调用点 | 契约 |
|---|---|---|
| `init` | `sched_init` 绑定类和队列后 | 准备空队列与策略参数。 |
| `enqueue` | 非当前任务被唤醒，或当前可运行任务重新调度时 | 加入一个未入队任务。封装排除 idle。 |
| `pick_next` | `schedule` 重新插入当前任务后 | 选出下一个任务或返回 `NULL`。不移除节点；Stride 在此记账。 |
| `dequeue` | 选中非空候选后立即调用 | 移除该节点并清理归属。选中自己时也要执行。 |
| `proc_tick` | 每次时钟中断，当前进程存在且不是 idle | 更新策略状态，必要时请求调度；不直接切换。idle 由封装置标志。 |

**② Lab5 与 Lab6 的队列有何不同？** 只读对照本组 `/home/student/oslab/lab5-work/kern/schedule/sched.c`：Lab5 没有独立就绪队列，沿 `proc_list` 找到可运行者，睡眠和僵尸也在搜索范围内。Lab6 仍用全局表管理进程生命周期，另用 `run_queue` 存放等候 CPU 的进程。链表策略用 `run_list/run_link`，Stride 用堆根和 PCB 内嵌堆节点。通常正在运行的任务已出队，但仍是 `PROC_RUNNABLE`；不能只看状态推断是否在队。

**③ 三个框架函数如何分工？** [sched_init](../kern/schedule/sched.c#L51) 建立计时器链表、选类、指向静态队列并初始化；[wakeup_proc](../kern/schedule/sched.c#L72) 禁止唤醒僵尸，在本地中断保护下清除等待状态、改为可运行并将非当前任务入队，重复唤醒只警告；[schedule](../kern/schedule/sched.c#L97) 清除当前请求，重新排队、选择、移除候选并在必要时切换。睡眠和僵尸不会被自动放回队列。

**④ 内核启动时如何绑定策略？** [kern_init](../kern/init/init.c#L40) 依次调用 `sched_init`、`proc_init`、`clock_init`，随后开启中断并进入 `cpu_idle`。默认类指针为 `&default_sched_class`，名称为 `RR_scheduler`。`sched_init` 让 `rq` 指向静态队列 `__rq`，设置 `MAX_TIME_SLICE`，调用类的 `init` 并打印类名。随后 `proc_init` 建立 PID 0 的 idle，将其设为当前进程，并在该执行流中创建、唤醒 PID 1 的 init。FIFO 和 SJF 可由互斥的构建宏选择。Stride 的实测通过在隔离副本的 `sched_init` 中绑定 `stride_sched_class` 完成。

**⑤ 从中断到切换的实际路径是什么？** 下图表示正常时钟路径。阻塞、退出可以主动进入调度；`do_yield` 只设置标志。中断返回判断使用本次陷入前的特权态。

~~~mermaid
flowchart TD
    T["S 态时钟中断：保存陷阱帧，进入 trap"] --> I["interrupt_handler：预约下一次事件，ticks 增一"]
    I --> C{"current 存在？"}
    C -->|否| R["按原路径返回"]
    C -->|是| A{"当前是 idle？"}
    A -->|是| F["设置 need_resched"]
    A -->|否| P["调度类 proc_tick：RR / Stride 扣片；FIFO / SJF 不抢占"]
    P --> U{"trap 原本来自用户态？"}
    F --> U
    U -->|否| K["保持请求；idle 在 cpu_idle 循环检查"]
    K -->|idle 循环检测到请求| S
    K -->|其他情况| R
    U -->|是| E{"PF_EXITING？"}
    E -->|是| X["do_exit：转为僵尸"]
    E -->|否| N{"need_resched？"}
    N -->|否| R
    N -->|是| S["schedule：保存并关闭本地中断，清当前请求"]
    X --> S
    W["do_wait 登记睡眠"] --> S
    S --> Q["若仍可运行则尝试入队；封装跳过 idle"]
    Q --> D{"pick_next 返回任务？"}
    D -->|是| H["dequeue 该任务"]
    D -->|否| L["选择 idleproc"]
    L --> B["next.runs 增一"]
    H --> B
    B --> V{"next 与 current 不同？"}
    V -->|是| J["proc_run：更新 current，切 satp，刷新 TLB，switch_to"]
    V -->|否| Z["恢复本次调用保存的中断状态"]
    J -->|原执行流以后恢复时| Z
~~~

[`trap()`](../kern/trap/trap.c#L162) 在返回用户态前先检查退出请求，再检查 `need_resched`。内核态陷入时保留该请求，后续由相应的调度点处理。[proc_run()](../kern/process/proc.c#L93) 修改页表根、执行 `sfence.vma`，接着由 [switch_to](../kern/process/switch.S) 保存和恢复 `ra`、`sp`、`s0–s11`。恢复的 `ra` 是目标执行流的续执行地址。新进程的首次运行沿 `forkret → forkrets` 进入[陷阱帧返回路径](../kern/trap/trapentry.S)，恢复通用寄存器与特权返回状态。

**⑥ 如何新增和选择策略？** 在 `kern/schedule` 实现或复用五个回调，导出带名称的 `struct sched_class`，在[调度类声明](../kern/schedule/default_sched.h)中声明，在 `sched_init` 绑定。只在必要时增加 PCB 字段，并在初始化和首次唤醒前准备好。现有 [Makefile](../Makefile#L147) 自动收集该目录的 C 文件；切换宏应用干净副本，避免对象仍使用旧结构布局。先测空队列、重复入队保护、同权和时间片边界，再在真实启动日志核对实际类名及退出回收。

## 3. 模块二：RR 与官方集成评分

### 3.1 轮转策略及边界

[RR 实现](../kern/schedule/default_sched.c) 不读取优先级。下表中链表操作见 [list.h](../libs/list.h)，每个回调的队列操作均为 O(1)。

| 操作 | 实现 | 边界与可检查结果 |
|---|---|---|
| 初始化 | `list_init(&rq->run_list)`，计数归零，最大时间片设为 5 | 即使测试传入全零队列，也不能依赖启动函数预填上限。 |
| 入队 | 断言 `rq == NULL`（指进程的归属字段）且节点为空；`list_add_before` 在哨兵前插入即队尾 | 剩余片在 1 到 5 时保留，非正或超过上限才重置。登记归属并增计数。 |
| 选取 | 从哨兵的 `list_next` 取队首，用 `le2proc` 还原 PCB | 空表返回 `NULL`。选取不摘链；单任务可以重新选中自己。 |
| 出队 | 校验归属、节点非空及正计数；`list_del_init` 摘链并恢复自环 | 清空进程的 `rq`，减计数，保证下次可再次入队。 |
| 时钟 | 正的 `time_slice` 每次减 1；非正则置 `need_resched` | 从 1 到 0 当次即请求调度；不在中断回调内切栈，也不因已为零继续下减。 |

**同名 `schedule()` 的变化。** Lab5 在关中断后以当前的 `list_link` 为起点（idle 从哨兵开始）循环扫描全局表，跳过非运行态，最坏 O(进程数)。Lab6 将候选集的维护分摊到唤醒与调度，当前任务若仍可运行就交给调度类重新入队，随后通过 `pick_next` 与 `dequeue` 选取并移出候选。对于 RR，重新入队的位置是队尾。若沿用 Lab5 的扫描方式，选取与出队就会绕过调度类，RR 的就绪顺序和 Stride 的累计值都无法决定下一个进程，就绪队列也缺少相应的出队更新。两个版本都清除当前请求，无候选时回退到 idle，并增加 `next->runs`。只有目标变化时才调用 `proc_run`，所以 `runs` 记录选中次数。

**时间片、优先级和多核。** [clock.c](../kern/driver/clock.c) 每次向后预约 100000 个计数，10 MHz 下名义约 10 ms；5 tick 约 50 ms。片短可缩短交互等待，但保存现场、切换页表及缓存扰动更频繁；片长会使短任务在长任务后等待更久。若有 n 个持续就绪、全用完时间片的同级任务，忽略开销，刚重新排队者通常还要等约 (n−1) 个片。这个估计不涵盖内核延迟和阻塞。

若题目改为优先级 RR，可以把原规格改为如下**未实施的提示词**：

> 保留原 RR 作为默认策略。新增可选的加权 RR，仍按队尾入、队首出。把优先级规范到 1–5，时间片耗尽时按“基础片 × 权重”配置有上限的新片；有效余片保留，修改优先级不立即补满。不得同时套用原 RR 的固定 5 tick 截断。测试同权轮转、零值与超限、睡眠唤醒、动态改权和持续 CPU 负载；既报告长期服务份额，也测低权重任务的首次等待。不得按测试 PID 或预期输出写死结果。

该方案通过可变时间片分配 CPU 时间，Stride 则通过权重改变选取频率。本实验的调度实现按单 hart 运行。扩展到多核时，本地关中断只能保护当前 hart。规格需要补充每核 `current`、idle 和运行队列、队列与状态同步规则、迁移的固定加锁顺序、负载均衡与亲和性、远程唤醒 IPI 以及跨核 TLB 失效协议。验收应检查进程迁移期间的队列归属，并保证同一 PCB 同时最多归属一个运行队列或由一个核执行。

### 3.2 为什么是 30/60，再到 60/60

[grade 目标](../Makefile#L266) 在外置目录复制工程；[inject.py](../tools/inject.py) 复制官方测试并在 `sched_init` 末尾依次调用 RR 和 Stride 断言。[grade.sh](../tools/grade.sh#L333) 用 `DEBUG_GRADE` 构建 `priority`。断言使用模拟队列，不会把真实运行类改为 Stride。用户程序项检查指定启动、fork、优先级、退出和回收字符串并排除用户 panic，**不要求**输出精确的 `1 2 3 4 5`。

| 项目 | 基线 | 修复后 | 检查对象 |
|---|---:|---:|---|
| RR | 10/10 | 10/10 | 类名、回调、初始化、入队、取首、扣片和出队 |
| Stride | 10/10 | 10/10 | 先选累计值 0 的 PID 101，而非 100 的 PID 102；累计增加、到期请求及清空堆 |
| priority | 0/30 | 30/30 | 用户程序完成及资源回收 |
| 启动自检 | 10/10 | 10/10 | 物理页、页表、SLOB、VMA、虚拟内存和定时器 |
| **总分 / make 退出码** | **30/60 · 2** | **60/60 · 0** | [原评分](grade-baseline/grade.log) · [原状态](grade-baseline/grade.status) · [修复后评分](grade-fix/grade.log) · [修复后状态](grade-fix/grade.status) |

[基线串口](grade-baseline/serial.log) 中两项 PASS 后已经进入用户程序，首个失败项是缺少 `all user-mode processes have quit.`，接着缺少资源通过标记。以下为串口原文节选：

~~~text
100 ticks
End of Test.
kernel panic at kern/trap/trap.c:27:
    EOT: kernel seems ok.
~~~

[`sys_gettime`](../kern/syscall/syscall.c)返回 `ticks × 10` 毫秒。[priority.c](../user/priority.c) 每完成 4000 轮才检查一次，自启动计时严格超过 2000 ms 后才退出。第 100 tick 对应约 1000 ms，评分镜像因此在子进程退出、父进程回收之前结束。脚本为 QEMU 设定 30 秒 CPU 限额，并配置 [GDB 的 `readline` 断点](grade-baseline/gdb.in)。外层复核命令另设 120 秒墙钟超时。基线记录的用时为 2.2 秒，提前关机的判断来自上述串口和 [panic.c 中的 SBI 关机路径](../kern/debug/panic.c#L30)。归档中的 GDB 文件记录了断点配置。

修复只移除 `print_ticks` 的人工 panic，将评分关机放在 [init_main](../kern/process/proc.c#L969) 的成功标记之后。它先以 `do_wait(0, NULL)` 回收至 `-E_BAD_PROC`，确认只剩两个进程且无子进程，再比较活跃堆容量及 `nr_free_pages() + kmalloc_pool_pages()`。后者把 [SLOB](../kern/mm/kmalloc.c) 保留的池页加回，前者单独检查仍在使用的容量。失败仍 panic，只有成功并定义 `DEBUG_GRADE` 才调用 `sbi_shutdown()`。这不是延长超时或跳过检查。

[修复后串口](grade-fix/grade-serial.log) 经过两次 `100 ticks`，PID 3–7 全部退出，末尾为：

~~~text
main: wait pids over
sched result: 1 1 1 1 1
all user-mode processes have quit.
init resources: live bytes 704 -> 704, pool pages 2 -> 2, free pages 31531 -> 31531
init check memory pass.
~~~

[普通 hello](grade-fix/hello-serial.log) 在两项成功标记之后又打印 8 次时钟日志，由外层 timeout 停止，退出 124。此值不属于评分。FIFO 和 SJF 开发后的默认 RR 回归也分别为 [60/60](fifo/grade.log) 和 [60/60](sjf/grade.log)，退出码分别见 [FIFO 回归](fifo/grade.status) 与 [SJF 回归](sjf/grade.status)。

## 4. 模块三：Stride 的机制、证明与观测

### 4.1 如何用斜堆安排下一次服务

[Stride 实现提示词的规格](prompt.md#L623)同时约定了取最小累计值、斜堆状态同步、时间片处理和无符号回绕。以下逐项对照实际实现，并用独立的 `priority` 运行检验权重分配趋势。

[Stride 实现](../kern/schedule/default_sched_stride.c) 用 [skew_heap.h](../libs/skew_heap.h) 的合并操作维护最小堆。队列的 `lab6_run_pool` 是堆根，PCB 的同名字段是内嵌节点。初始化根为空、计数为零、最大时间片为 5。入队保留合法余片，插入节点并登记 `rq` 和计数。合并函数精确判断 `comp(a,b) == -1`，所以比较器必须规范化为 −1、0、1，不能把任意负差原样返回。

空堆的 `pick_next` 返回 `NULL`。否则取根，**每选中一次**给它增加一步，随后由 `schedule` 立即 `dequeue` 该根，合并左右子堆、清节点和归属、减计数。增加的键可能暂时不再最小，在两步间不能再次按堆选取。取根本身 O(1)，斜堆插入和删除根的合并均摊 O(log n)，不保证每次都是对数时间。`proc_tick` 仍控制时间片，不会每个 tick 都增加累计值。

为避免名词混用，下文把 PCB 的 `lab6_stride` 称为**累计值** S，把一次加数称为**步长** p。常量 B = `BIG_STRIDE = 0x7fffffffU`。权重 w > 0 时 p = max(1, ⌊B/w⌋)；零优先级防御性地按 1 处理，即加 B。即使 w 大于 B，也不会因整数除法得零而永远占据堆根。

### 4.2 回绕问题一：跨度上界何时成立？

令 `PASS_MAX` = P 为分析区间内所有步长的统一上界。`STRIDE_MAX − STRIDE_MIN ≤ PASS_MAX` 约束的是同一活跃集合在**尚未取模的逻辑计数轴**上的跨度。假设初始跨度 ≤ P，每次只增加一个最小值，步长在 (0,P] 内，新加入者进入时也保持这一跨度上界。空集无须比较，单个任务跨度为零。

设当前最小值 m、最大值 M 且 M ≤ m + P。被选中者从 m 变为 m + p，其余仍在 [m,M]。更新后所有值都在 [m,m + P]，所以新跨度至多 P。删除或阻塞只缩小集合，不会扩大跨度。归纳即得结论。任意恢复一个睡眠很久的旧计数或在运行很久后直接插入零，则证明的前提不再成立。

本工程将当前任务计入上述逻辑活跃集合，即使它运行时已经出堆。新建或唤醒的非当前任务在 `wakeup_proc` 中先变为 `PROC_RUNNABLE`，入队时对齐非空堆根；堆空且当前不是 idle 时对齐当前任务，否则由第一个任务建立基准。当前任务重新入队保留刚更新的累计值。因此新加入者取已有活跃值，不扩大跨度。官方模拟 PCB 未设为运行态，保留测试指定的 0 和 100，不靠这个分支改变断言输入。

### 4.3 回绕问题二：32 位比较为什么只用半圈？

先做模 2³² 的 `uint32_t` 减法，再在本实验 RV64 GCC 补码环境将结果解释为 `int32_t`。真实差的绝对值必须严格小于 2³¹，才能从结果的符号唯一确定逻辑先后。例如 `0xfffffff0 − 0x00000005` 按模解释为 −21，前者的逻辑计数较小。恰差 `0x80000000` 时，两种减法方向会得到相同位型，先后关系无法判定。本实现取 `BIG_STRIDE = 2³¹ − 1 = 2147483647`，以该常量作为所有允许权重的统一步长上界。权重为 1 时达到上界，任意两个活跃累计值的逻辑差仍落在可判定范围内。

### 4.4 长期比例的推导与限制

固定一组持续可运行、权重不变的进程，不阻塞、不重新对齐。经过 N 次选择，进程 i 被选 nᵢ 次，则 Sᵢ(N) = Sᵢ(0) + nᵢpᵢ。初末跨度都不超过 P，故任意 i、j 满足：

~~~text
|nᵢpᵢ − nⱼpⱼ| ≤ 2P
nᵢ / N → (1/pᵢ) / Σⱼ(1/pⱼ) ≈ wᵢ / Σⱼwⱼ
~~~

第一式除以 N 后误差趋零，再用 Σnᵢ = N 归一化得到第二式。最后的近似要求 pᵢ 接近 B/wᵢ，忽略取整与最小步长截断。若每次都用完相同长度的时间片，则选中次数份额也近似 CPU 时间份额。主动让出、剩余片、阻塞、权重变化和计数重新对齐会破坏这些条件。不能把该推导当成短时测试必须精确达标的断言。

### 4.5 同一 priority 程序的 RR 与 Stride

数据取自独立手动运行的 [RR 串口](progress.md#L480-L507) 和 [Stride 串口](progress.md#L745-L771)，不是另一次官方评分的计数。父进程设优先级 6，五个子进程依创建次序设 1–5，运行相同的 `spin_delay`。`acc` 是循环次数，父进程按 PID 回收和打印，不按退出先后配对。两次手动观察均通过回收检查，最终由 timeout 停止，退出 124。

| 权重 | PID | RR acc | RR / 首项 | Stride acc | Stride / 首项 | 相对目标偏差 |
|---:|---:|---:|---:|---:|---:|---:|
| 1 | 3 | 724000 | 1.000 | 264000 | 1.000 | 0.0% |
| 2 | 4 | 748000 | 1.033 | 528000 | 2.000 | 0.0% |
| 3 | 5 | 720000 | 0.994 | 688000 | 2.606 | −13.1% |
| 4 | 6 | 708000 | 0.978 | 836000 | 3.167 | −20.8% |
| 5 | 7 | 660000 | 0.912 | 1036000 | 3.924 | −21.5% |

偏差 = (Stride 未取整比值 / 权重 − 1) × 100%。程序用整数表达式 `(status[i] * 2 / status[0] + 1) / 2` 得到 RR 的 `1 1 1 1 1` 与 Stride 的 `1 2 3 3 4`。后者的原始计数严格递增，显示相同的两个 3 不代表工作量相同。RR 计数接近且不按权重递增；Stride 确实给高权重更多机会，但测试使用共同的系统时间截止点，不是每个进程独立运行两秒。子进程首次执行后才设置权重，首次选取已经记账，另有启动开销、有限次调度及每 4000 轮采样带来的误差。一次观测无法定量分离这些影响。

## 5. Challenge 1：非抢占调度与统一实验

### 5.1 实现及边界验证

[FIFO 与 SJF 实现](../kern/schedule/default_sched_fifo.c)共用初始化、入队、出队和空操作的时钟回调。队尾追加、摘链后恢复自环，维护 `rq` 和 `proc_num`；空队列返回 `NULL`。不因时间片到期请求抢占，也不抹掉显式让出请求。阻塞和退出仍会调度。FIFO 取队首，O(1)；SJF 从头扫描，O(n)，只在提示更小时替换同类候选，同值按入队顺序。非零提示优先于零，全部无提示时退化为 FIFO。这两种策略都不会在一个长任务已运行后强行抢占它。

**工作量提示。** [用户库](../user/libs/ulib.c)的 `fork_with_burst` 通过 [ecall 封装](../user/libs/syscall.c) 复用 `SYS_fork`；`a0` 为调用号，`a1` 传 64 位提示。[sys_fork](../kern/syscall/syscall.c) 只在 SJF 且参数非零时走 [do_fork_with_burst](../kern/process/proc.c#L468)，先验证再缩窄，接受 1 至 2147483647。零沿用无提示 `do_fork`，内核线程仍保留原有克隆语义。`fork_common` 在首次唤醒前写入 SJF 专用 PCB 字段。没有新增调用号，也没有把实测运行时间当作先验提示。

| 独立测试 | 输入与边界 | 真实观察 |
|---|---|---|
| [FIFO 源码](fifo/abc.c) · [串口](fifo/fifo-serial.log) | A、B、C 依次就绪 | A 从 20 到 660 ms，计算 640 ms，超过 12 个名义 RR 时间片。B 在 A 后开始，C 在 B 后开始。 |
| [SJF 源码](sjf/abc.c) · [串口](sjf/sjf-serial.log) | 提示分别为 2 亿、3000 万、1000 万 | 三条 ready 都在第一条 start 之前；C 20–60、B 70–170、A 170–840 ms。 |
| SJF 回退 | 全为 100；全用普通 fork；仅 B 有提示 | 分别为 ABC、ABC、BAC。四批均有 `ABC reaped`。 |
| SJF 非法值 | `0x80000000`、`0x100000001`、转为无符号的 −1 | 均返回 `-E_INVAL`，随后 wait 返回 `-E_BAD_PROC`，未生成子进程。 |

两次独立测试都出现 `init check memory pass.`，之后由外层超时结束。早期 ready 是父进程在 fork 返回后的确认，计时分辨率为 10 ms。下列统一实验改在内核记录真实入队，**没有把早期时间混入均值**。

### 5.2 实验控制、公式与数据

[统一负载](challenge1/abc.c) 的三个任务均从 1 开始，对 32 位无符号数重复执行 `value = value * 1664525U + 1013904223U`。循环次数与校验值分别为 A：200000000 → 2901053953，B：30000000 → 2630463361，C：10000000 → 818035329。SJF 只获知循环次数。父进程收齐退出码后才输出结果。QEMU 统一使用 virt、1 hart、128 MiB，按 ABC 和 CBA 顺序创建。3 轮轮换策略运行先后；每次独立启动，固定到达**顺序**而非锁定 fork 间隔。

[临时测量补丁](challenge1/trace.patch) 在本地中断保护下将事件写入内存，回收完成后统一打印。Q 是类回调完成入队；D 是选中、尚未摘链，即调度器分配 CPU 的时点，并非用户态首条指令；X 是退出路径释放用户空间后写入 `PROC_ZOMBIE`，不是父进程 wait 的时间。按 PID 关联，三个任务中最早 Q 为批次时间零点。

本机 QEMU 4.1.1 源码 `hw/riscv/virt.c:152` 将设备树 `timebase-frequency` 设为 `SIFIVE_CLINT_TIMEBASE_FREQ`，其值见 `include/hw/riscv/sifive_clint.h:51`，为 10000000 Hz。[rdtime](../libs/riscv.h) 每计数名义为 0.1 μs，**计数差除以 10000 得毫秒**。这是时间基准的分辨率，并不保证测量误差只有 0.1 μs。内核 tick 约 10 ms；同一 tick 内按原始计数先后，相同计数按单 hart 写入序号定序。

| 指标 | 定义 |
|---|---|
| 响应时间 | 第一次 D − 第一次 Q |
| 累计就绪等待 | 同一 PID 每个 Q 与随后对应的 D 配对，求 Σ(Dᵢ − Qᵢ)，含初次和重新入队；不含阻塞时间 |
| 周转时间 | X − 第一次 Q |
| 批耗时及吞吐量 | 最晚 X − 最早 Q，单位 ms；每次吞吐量 = 3000 / 批耗时，单位任务/s |

例如 [RR-ABC-1 串口](challenge1/raw/RR-ABC-1.serial) 中，A 首次 Q 和 D 计数分别为 940712、1100569，响应 15.9857 ms。它共获选 14 次，累计等待 184.4973 ms，周转 936.8825 ms。重复选中同一任务也有 Q、D，不一定发生上下文切换。

所有 18 次的前三个子任务事件均为按预设顺序入队，再发生首次选取。共 54 个校验值全部正确，18 次均有 `init check memory pass.` 且退出 0。没有无效样本。核对材料：[530 条事件](challenge1/events.csv) · [145 段等待](challenge1/waits.csv) · [54 份任务数据](challenge1/tasks.csv) · [18 次调度序列与指标](challenge1/runs.csv) · [逐次结果及串口链接](challenge1/README.md)。

### 5.3 六组均值

每组先在每次运行内对 A/B/C 求三项时间的均值，再对三次运行等权平均。吞吐量取三次各自比值的算术平均，而非用均值耗时反推。首次选取只列每个任务第一次得到 CPU 的顺序，RR 的全部轮转见逐次数据。

| 入队 | 策略 | 首次选取 | 退出 | 平均响应 ms | 平均等待 ms | 平均周转 ms | 整批耗时 ms | 吞吐量 任务/s |
|---|---|---|---|---:|---:|---:|---:|---:|
| ABC | RR | ABC | CBA | 69.21 | 183.10 | 502.41 | 979.24 | 3.074 |
| ABC | FIFO | ABC | ABC | 558.68 | 558.68 | 867.81 | 943.86 | 3.179 |
| ABC | SJF | CBA | CBA | 77.97 | 77.97 | 423.76 | 1053.27 | 2.903 |
| CBA | RR | CBA | CBA | 51.80 | 112.19 | 422.46 | 948.66 | 3.162 |
| CBA | FIFO | CBA | CBA | 79.92 | 79.92 | 394.15 | 959.07 | 3.135 |
| CBA | SJF | CBA | CBA | 78.15 | 78.15 | 381.61 | 928.55 | 3.233 |

**长任务 A 单列**（[原始汇总 CSV](challenge1/summary.csv)）：

| 入队 | 策略 | A 响应 ms | A 等待 ms | A 周转 ms |
|---|---|---:|---:|---:|
| ABC | RR | 18.45 | 207.07 | 979.24 |
| ABC | FIFO | 16.27 | 16.27 | 782.35 |
| ABC | SJF | 181.43 | 181.43 | 1053.27 |
| CBA | RR | 92.10 | 159.46 | 934.34 |
| CBA | FIFO | 172.52 | 172.52 | 943.22 |
| CBA | SJF | 162.27 | 162.27 | 910.92 |

- **RR：先得到机会不等于先完成。** ABC 时，A 在 18.45 ms 就开始，但被多次重新排队，累计等了 207.07 ms。两组平均响应均最短，适合重视交互响应、难以预知任务长度的系统。
- **FIFO：长任务会挡住队尾。** ABC 时 B、C 平均分别等待 774.62、885.15 ms；反向入队时降至 51.09、16.15 ms。适合长度接近或要求严格到达顺序的批处理，不适合长短混合且短作业有延迟要求的负载。
- **SJF：用长任务的等待换取短任务更早完成。** ABC 时 C 的平均周转从 FIFO 的 927.96 ms 降至 44.39 ms，A 的首次等待却从 16.27 ms 增至 181.43 ms。适合工作量可估计的离线队列。提示失真可能导致误排，短任务持续到达可能使长任务饥饿；本实验只验证有限批次。CBA 时 FIFO 与 SJF 的真实次序相同。
- **吞吐量没有稳定赢家。** [SJF-ABC 第 2 次](challenge1/raw/SJF-ABC-2.serial) 批耗时 1267.34 ms，另两次为 958.37、934.11 ms。它满足所有有效性条件，故保留。三次样本和宿主运行波动不足以说明策略的固有吞吐量差距，也不能把这一次偏慢归因于某一条时钟日志。

## 6. 复现方法、问题与理论联系

### 6.1 材料核对与复现

在已配置 RISC-V 工具链和 QEMU 的 Ubuntu 环境中，从 Lab6 工程根目录运行下列命令。新日志写入临时目录。[run.py](challenge1/run.py) 会建立源码副本，应用插桩补丁并运行各组实验。[analyze.py](challenge1/analyze.py) 从串口重建五份 CSV。运行脚本需要在 PATH 中提供支持 [`trace.patch`](challenge1/trace.patch) 所用格式的 `apply_patch`。

~~~bash
out=$(mktemp -d /tmp/lab6-replay.XXXXXXXX)
python3 report/challenge1/run.py "$out/raw"
python3 report/challenge1/analyze.py "$out/raw"
cat "$out/summary.csv"
~~~

六个干净副本均使用 `make build-abc`，通过 `DEFS+=` 传入 `-DDEBUG_GRADE` 以便检查后关机；FIFO、SJF 分别另加 `-DLAB6_SCHED_FIFO`、`-DLAB6_SCHED_SJF`，反序组加 `-DABC_REVERSE`。这里没有评分注入。[完整命令索引](challenge1/raw/commands.jsonl) 包含每个构建与 QEMU 调用的参数、目录、日志名和退出码。所有副本使用：

~~~bash
timeout -k 2s 15s qemu-system-riscv64 -machine virt -smp 1 -m 128M -nographic -bios default -device loader,file=bin/ucore.img,addr=0x80200000
~~~

**单项与官方测试的区别。** 早期单项测试应分别把 [FIFO 测试](fifo/abc.c) 或 [SJF 测试](sjf/abc.c) 复制到干净副本的 `user/abc.c`，执行 `make build-abc 'DEFS+=-DLAB6_SCHED_FIFO'` 或 `make build-abc 'DEFS+=-DLAB6_SCHED_SJF'`，直接启动对应镜像。见 [FIFO 命令](progress.md#L1045) 与 [SJF 命令](progress.md#L1103)。手动 Stride 用[副本内绑定差异](progress.md#L610-L625)选择 `stride_sched_class`，再 `make build-priority`，不是定义一个未实现的宏。

官方复核则应在另一个无插桩、无选项的干净副本内执行下列 Bash 命令，先确认 localhost:1234 未被占用。`GRADE_TMP` 必须为独立新目录，Makefile 会删除它；使用 [历史保存步骤](progress.md#L821-L845)可在自动清理前另存串口。

~~~bash
grade=$(mktemp -d /tmp/lab6-grade.XXXXXXXX)
timeout -k 5s 120s make grade GRADE_TMP="$grade" 2>&1 | tee ../grade.log
status=${PIPESTATUS[0]}
printf '%s\n' "$status"
~~~

**复核证据。** 对归档串口重新运行分析器，得到 18 次有效运行、54 个任务和 145 段就绪等待区间，重建的五份 CSV 与存档逐字节一致。统一实验归档包含测试源码、插桩补丁、运行与分析脚本、六组构建记录与 18 份原始串口。复现者需准备交叉工具链、QEMU 及其固件和 `apply_patch`。不同宿主机上的运行时长可能波动。

早期 RR 与 Stride 的手动 `priority` 命令和串口摘录见[实验记录](progress.md#L393-L806)。[宿主机 Stride 补充边界测试](progress.md#L553-L570)留有结果摘要，官方断言与最终验收另有独立日志。评分脚本丢弃了 GDB 会话输出，提前关机的定位依据是基线串口与关机代码。

### 6.2 操作系统原理与实验边界

本实验把**策略与机制分离**落到函数表与上下文切换上；通过进程状态和队列归属区分“可运行”“正在执行”“等待资源”；通过时钟中断和安全返回点区分抢占请求与实际换人。[do_wait](../kern/process/proc.c#L566) 与 [do_exit](../kern/process/proc.c#L513) 的睡眠登记、子进程唤醒和僵尸回收体现了避免丢失唤醒与资源所有权转移。页表切换、内核栈和陷阱帧说明进程切换还要维护地址空间隔离。等待、响应、周转和吞吐量衡量的是不同目标，不能只用一个分数评价策略。

本次未实现或实证多核负载均衡与迁移、优先级反转和继承、实时调度的可调度性分析、I/O 密集负载的动态预测、抢占式最短剩余时间或 CFS。长期比例证明也不等于完成了长期运行、对抗性饥饿或多核压力测试。

## 7. 小组分工与最终验收

四处 Lab6 实验标记保留原编号和任务说明，仅将署名占位符替换为对应成员的学号。模块一的两个任务由同一成员负责。

| 标记与位置 | 模块 | 姓名 | 学号 | 具体分工 |
|---|---|---|---|---|
| [function1-1 · proc.c:107](../kern/process/proc.c#L107) | 模块一 | 母焯行 | 2513960 | 初始化 PCB、运行队列节点、时间片及 Stride 字段 |
| [function1-2 · trap.c:94](../kern/trap/trap.c#L94) | 模块一 | 母焯行 | 2513960 | 接入时钟节拍回调，分析调度请求和上下文切换流程 |
| [function2 · default_sched.c:7](../kern/schedule/default_sched.c#L7) | 模块二 | 罗熙媛 | 2514039 | 接通调度框架，实现 RR 五个回调、队列及时间片边界处理，验证 RR 基线 |
| [function3 · default_sched_stride.c:8](../kern/schedule/default_sched_stride.c#L8) | 模块三 | 谢北宸 | 2513513 | 实现斜堆 Stride 调度、步长和回绕处理，分析权重与实测比例 |

**Challenge 1：谢北宸（2513513）** 负责非抢占式 FIFO、带工作量提示的 SJF、边界验证，以及 RR/FIFO/SJF 的[统一实验与指标分析](challenge1/README.md)。该部分不另增基础模块署名标记。

提交源码以 [RR 为默认调度类](../kern/schedule/sched.c#L62)，默认用户程序为 [`hello`](../kern/process/proc.c#L958)。实验材料包括[完整提示词](prompt.md)、[实验记录](progress.md)、[官方评分证据](final-grade/grade.log)及 [Challenge 1 的数据与复现文件](challenge1/README.md)。

**署名后验收。** 在隔离副本中按默认 RR 配置复跑官方评分，得到[总分 60/60](final-grade/grade.log)与[退出码 0](final-grade/grade.status)。[验收串口](final-grade/grade-serial.log)记录了两项调度断言通过、用户程序完成和资源回收检查通过。
