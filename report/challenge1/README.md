# Challenge 1｜同一 CPU 负载下的 RR、FIFO 与 SJF

2026-12-17 · oslabubuntu · Lab6 · QEMU 4.1.1 / RISC-V virt，单 hart、128 MiB

**结论：短任务是否排在长任务后面，决定了 FIFO 与 SJF 的差距。** 长任务先入队时，SJF 将短任务 C 的平均周转从 FIFO 的 927.96 ms 降到 44.39 ms，但 A 在首次运行前多等了 165.16 ms。短任务先入队时，两者实际选取次序相同。两组中 RR 的三任务平均首次响应均最短，不能把首次响应和累计等待混为一谈。

## 1. 统一测量的六组结果

每组 3 次独立启动。三任务平均值先在单次内求均值，再对 3 次等权平均。首次选取列按每个任务第一次 D 的先后排列，非全部调度序列。各组 3 次首次顺序和退出顺序均一致。

| 入队 | 策略 | 首次选取 | 退出 | 平均响应 ms | 平均等待 ms | 平均周转 ms | 整批耗时 ms | 吞吐量 任务/s |
|---|---|---|---|---:|---:|---:|---:|---:|
| ABC | RR | ABC | CBA | 69.21 | 183.10 | 502.41 | 979.24 | 3.074 |
| ABC | FIFO | ABC | ABC | 558.68 | 558.68 | 867.81 | 943.86 | 3.179 |
| ABC | SJF | CBA | CBA | 77.97 | 77.97 | 423.76 | 1053.27 | 2.903 |
| CBA | RR | CBA | CBA | 51.80 | 112.19 | 422.46 | 948.66 | 3.162 |
| CBA | FIFO | CBA | CBA | 79.92 | 79.92 | 394.15 | 959.07 | 3.135 |
| CBA | SJF | CBA | CBA | 78.15 | 78.15 | 381.61 | 928.55 | 3.233 |

原始精度见 [summary.csv](summary.csv)。吞吐量为各次比值的平均，不等于 3 除以平均耗时。18 次均有效，未排除任何一次；54 个校验值、18 个内存回收标记、18 个 QEMU 退出码 0 均已核对。所有样本的前三个子任务事件都是依次入队 Q，没有子任务在三者到齐前获选。先前 [FIFO](../fifo/fifo-serial.log) 和 [SJF](../sjf/sjf-serial.log) 的 ABC 次序与本轮一致；旧测试在用户态打印，未混入本轮统计。

### 单独看长任务 A

| 入队 | 策略 | 平均响应 ms | 平均等待 ms | 平均周转 ms |
|---|---|---:|---:|---:|
| ABC | RR | 18.45 | 207.07 | 979.24 |
| ABC | FIFO | 16.27 | 16.27 | 782.35 |
| ABC | SJF | 181.43 | 181.43 | 1053.27 |
| CBA | RR | 92.10 | 159.46 | 934.34 |
| CBA | FIFO | 172.52 | 172.52 | 943.22 |
| CBA | SJF | 162.27 | 162.27 | 910.92 |

- **FIFO**：ABC 时，B、C 平均分别等 774.62、885.15 ms 才得到 CPU。反转后等候降至 51.09、16.15 ms。长任务在队首会挡住后面的短任务。适合希望按到达顺序处理、任务时长接近的批处理；不适合长短混合且短任务延迟敏感的队列。
- **RR**：5 个内核 tick 的时间片，名义约 50 ms。ABC 时 A 很早得到 CPU，但随后要多次重新排队，累计等待 207.07 ms。每轮 A 被选中 14 或 15 次，包含只剩它可运行时的再次选中，不等同于切换进程的次数。适合多用户交互和事先不知道运行时长的共享负载。例：CBA 时 B 在 RR 下平均周转 277.13 ms，高于 FIFO 的 181.12 ms；先获得机会不等于先完成。
- **SJF**：用执行前已知的循环次数作为估计，非事后使用实测耗时。ABC 时 B、C 平均周转为 173.62、44.39 ms；C 在三者到齐后立即被选，平均响应 0.44 ms，代价是长任务 A 虽先到却最后开始。适合长度可估计、以短作业周转为目标的批队列。提示不准会选错；持续有短作业到来时长任务可能饥饿，本次有限批次没有测试饥饿。非抢占式 SJF 也不能抢走已运行长任务的 CPU。
- **吞吐量不可简单排名**：相同总计算量下，每组仅 3 次，计时包含模拟器与宿主运行波动。SJF-ABC 三批耗时 958.37、1267.34、934.11 ms；第二批实际通过全部检查，A 从选中到退出约 1088.48 ms。这批吞吐量仅 2.367 任务/s，拉低均值，日志还出现一次原有的 100 ticks；不能据此认定算法开销或串口是原因。CBA 下 FIFO、SJF 顺序完全相同，微小耗时差异也不足以支持固定优劣。

## 2. 逐次记录

链接为该次完整串口。每个字母代表一次子任务选中，包含同一进程连续再次被选。为可读性省略父进程和 init 的选取；[events.csv](events.csv) 保留完整事件。退出顺序按进入僵尸状态的次序，不是父进程输出校验值的顺序。

| 运行 | 全部子任务选取 | 退出 | 响应 ms | 等待 ms | 周转 ms | 批耗时 ms | 任务/s |
|---|---|---|---:|---:|---:|---:|---:|
| [RR-ABC-1](raw/RR-ABC-1.serial) | ABCABABAAAAAAAAAAA | CBA | 63.22 | 169.01 | 474.68 | 936.88 | 3.202 |
| [FIFO-ABC-1](raw/FIFO-ABC-1.serial) | ABC | ABC | 551.34 | 551.34 | 855.82 | 929.67 | 3.227 |
| [SJF-ABC-1](raw/SJF-ABC-1.serial) | CBA | CBA | 77.87 | 77.87 | 392.01 | 958.37 | 3.130 |
| [RR-CBA-1](raw/RR-CBA-1.serial) | CBABABAAAAAAAAAAAA | CBA | 49.66 | 111.33 | 424.81 | 956.75 | 3.136 |
| [FIFO-CBA-1](raw/FIFO-CBA-1.serial) | CBA | CBA | 84.29 | 84.29 | 420.36 | 1023.79 | 2.930 |
| [SJF-CBA-1](raw/SJF-CBA-1.serial) | CBA | CBA | 88.09 | 88.09 | 400.88 | 963.63 | 3.113 |
| [FIFO-ABC-2](raw/FIFO-ABC-2.serial) | ABC | ABC | 560.22 | 560.22 | 871.08 | 947.67 | 3.166 |
| [SJF-ABC-2](raw/SJF-ABC-2.serial) | CBA | CBA | 76.91 | 76.91 | 494.09 | 1267.34 | 2.367 |
| [RR-ABC-2](raw/RR-ABC-2.serial) | ABCABABAAAAAAAAAAAA | CBA | 80.71 | 211.92 | 557.57 | 1061.85 | 2.825 |
| [FIFO-CBA-2](raw/FIFO-CBA-2.serial) | CBA | CBA | 78.22 | 78.22 | 382.25 | 929.39 | 3.228 |
| [SJF-CBA-2](raw/SJF-CBA-2.serial) | CBA | CBA | 70.79 | 70.79 | 369.62 | 910.48 | 3.295 |
| [RR-CBA-2](raw/RR-CBA-2.serial) | CBABABAAAAAAAAAAAA | CBA | 52.49 | 112.23 | 421.63 | 946.17 | 3.171 |
| [SJF-ABC-3](raw/SJF-ABC-3.serial) | CBA | CBA | 79.13 | 79.13 | 385.18 | 934.11 | 3.212 |
| [RR-ABC-3](raw/RR-ABC-3.serial) | ABCABABAAAAAAAAAAA | CBA | 63.70 | 168.38 | 474.98 | 938.99 | 3.195 |
| [FIFO-ABC-3](raw/FIFO-ABC-3.serial) | ABC | ABC | 564.49 | 564.49 | 876.54 | 954.24 | 3.144 |
| [SJF-CBA-3](raw/SJF-CBA-3.serial) | CBA | CBA | 75.57 | 75.57 | 374.34 | 911.54 | 3.291 |
| [RR-CBA-3](raw/RR-CBA-3.serial) | CBABABAAAAAAAAAAAA | CBA | 53.24 | 113.00 | 420.92 | 943.07 | 3.181 |
| [FIFO-CBA-3](raw/FIFO-CBA-3.serial) | CBA | CBA | 77.25 | 77.25 | 379.85 | 924.02 | 3.247 |

- [runs.csv](runs.csv)：18 次运行的完整序列、指标和 A 的单独指标。
- [tasks.csv](tasks.csv)：54 行，含 PID、轮数、校验值、首次就绪、首次选中、退出、三项时间和选中次数。
- [waits.csv](waits.csv)：145 段等待，按任务编号，列出每一对 Q、D 的事件序号和起止时刻。
- [events.csv](events.csv)：530 条内核事件，含原始 rdtime、tick、序号及相对毫秒；非 A/B/C 进程以减号标识。相对批次起点之前的系统事件可为负数。
- [raw/commands.jsonl](raw/commands.jsonl)：逐条实际命令、工作目录、日志文件名与返回值。完整补丁应用、编译、串口日志均在 [raw/](raw/)。

## 3. 负载、事件和公式

[abc.c](abc.c) 使用与前两轮相同的 volatile 无符号 32 位递推，初值 1，每轮乘 1664525 再加 1013904223，按 2³² 回绕。A/B/C 分别循环 200000000 / 30000000 / 10000000 次，预期校验值依次为 2901053953 / 2630463361 / 818035329。子进程不打印、不让出，以退出码携带结果，父进程按创建顺序 waitpid，全收齐后按任务名输出并核对。每组按相同顺序 fork，未人为冻结时钟或修改调度算法；入队相对间距受实际 fork 成本影响，并非三者同时到达。SJF 使用 fork_with_burst(rounds[index])，其余两者普通 fork。

[trace.patch](trace.patch) 仅用于临时树。在原有本地中断保护下将事件写入静态数组，最终回收和检查通过后统一输出。保留内核周期时钟日志。Q 是调度类完成入队；D 是 pick_next 返回非空、准备出队，即调度器把 CPU 分给该任务的时刻，不是用户态第一条指令，尚未发生的切换开销不算排队；X 是 do_exit 回收用户地址空间后标记 PROC_ZOMBIE，不是父进程稍后的回收时刻。事件按 PID 与校验记录对应，不能从 PID 大小推断任务长度。

QEMU 源码 hw/riscv/virt.c:152 和 include/hw/riscv/sifive_clint.h:51 指定 timebase-frequency 为 10000000 Hz。每个 rdtime 计数单位 0.1 µs，转换毫秒除以 10000；这是名义分辨率，不是端到端测量精度。内核 clock.c 用 100000 个计数预约下一次事件，约 10 ms/tick。先按 rdtime 排序，同一个 tick 内不强行视作同时；如读数也相同，以单 hart 缓冲区递增序号定序。表中时间以该批三个子任务最早的 Q 为零点。计算使用未舍入计数。

- 响应 = 首次 D − 首次 Q。
- 累计就绪等待 = 对同一 PID 的每个入队及紧随配对的选中求和 Σ(Dᵢ − Qᵢ)，含初次和每次再入队；不计阻塞或未入队时间。FIFO 和 SJF 任务各仅被选中一次，因此本负载下响应与等待相同。
- 周转 = X − 首次 Q。整批耗时 = 最晚 X − 最早 Q，含任务到达间距、父进程在窗口内的运行和调度开销；不含此前引导和此后打印、最终回收。吞吐量 = 3000 / 批耗时毫秒。
- 例：[RR-ABC-1](raw/RR-ABC-1.serial) 的 A 首次就绪 0、首次选中 15.9857、退出 936.8825 ms。14 段等待合计 184.4973 ms，前两段为 [0, 15.9857] 和 [71.0954, 170.1580] ms。

## 4. 复现

在主工程根目录执行。环境需 Python 3、apply_patch（同 Codex CLI 格式）、make、RISC-V 交叉编译器和 qemu-system-riscv64。使用新输出路径避免覆盖；实际本轮输出目录为 report/challenge1/raw，构建根为 /tmp/lab6-abc-79z9n4gz。

~~~bash
cd /home/student/oslab/lab6-work
out=$(mktemp -d /tmp/lab6-replay.XXXXXXXX)
python3 report/challenge1/run.py "$out/raw"
python3 report/challenge1/analyze.py "$out/raw"
cat "$out/summary.csv"
~~~

[run.py](run.py) 为每种策略和顺序创建独立源码树，复制 abc.c 到临时 user/，用 apply_patch 读取 trace.patch。下列六条 make 各在其对应的干净目录单独执行。DEBUG_GRADE 只为使用现有检查后关机路径；**没有执行评分注入，也没有改动官方评分规则**。普通构建与历史 60/60 评分不计入这批数据。

~~~bash
make build-abc 'DEFS+=-DDEBUG_GRADE'
make build-abc 'DEFS+=-DDEBUG_GRADE -DABC_REVERSE'
make build-abc 'DEFS+=-DDEBUG_GRADE -DLAB6_SCHED_FIFO'
make build-abc 'DEFS+=-DDEBUG_GRADE -DLAB6_SCHED_FIFO -DABC_REVERSE'
make build-abc 'DEFS+=-DDEBUG_GRADE -DLAB6_SCHED_SJF'
make build-abc 'DEFS+=-DDEBUG_GRADE -DLAB6_SCHED_SJF -DABC_REVERSE'
timeout -k 2s 15s qemu-system-riscv64 -machine virt -smp 1 -m 128M -nographic -bios default -device loader,file=bin/ucore.img,addr=0x80200000
~~~

6 次构建均成功，仅有既有 testbss.c:29 警告。3 轮均先 ABC 再 CBA，每轮轮换策略先后，串行执行，每次从新 QEMU 启动。[analyze.py](analyze.py) 核查退出码、实际策略、程序名、校验值、资源标记、事件完整及单调、入队顺序和每个任务的 (QD)+X 配对。预期的选取结果不作为剔除依据。失败样本原串口保留在 raw/，如有则在 rejected.csv 标注原因；本轮无无效样本。原始数据可用 python3 report/challenge1/analyze.py report/challenge1/raw 重新计算。
