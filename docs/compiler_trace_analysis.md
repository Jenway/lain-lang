# Lain 编译器 Trace 与资源占用分析报告

> 采集基线：`lainc_stage2.exe`（Windows x64，自举编译器源码 `src/driver/cli.lain` 全量自编译，`--opt` 模式）  
> 采集方式：`--trace <file.json> --bench`（Chrome Tracing `X` Span + `C` Counter + OS `GetProcessTimes` / `K32GetProcessMemoryInfo` / `std::mem` 堆分配统计）

---

## 一、Trace 与 Bench 机制

1. **OS 进程级 CPU 与内存采样（`std/os.lain`）**：
   - `os::ProcStats { rss_kb, peak_rss_kb, cpu_us }` 与 `os::proc_stats()`；
   - Windows 走 `GetProcessTimes` + `K32GetProcessMemoryInfo`；Linux 走 `getrusage(RUSAGE_SELF)`；LainVM 返回零值以保持无外部依赖。
2. **堆分配统计（`std/mem.lain`）**：
   - 在 `alloc_bytes` / `free_bytes` 中累计 `alloc_bytes_total()`、`alloc_calls_total()`、`free_calls_total()`。
3. **Trace 采样与 `--bench` 摘要（`std/diag/trace.lain`、`src/kernel/ir/opt.lain`、`src/driver/pipeline.lain`、`src/driver/cli.lain`）**：
   - 事件缓冲扩容至 `8192`；在各关键阶段打点 `rss_kb`、`peak_rss_kb`、`cpu_us`、`heap_alloc_kb`；
   - 优化管线细分为 `opt_prune_1`、`opt_procs`、`opt_inline`、`opt_icf`、`opt_prune_2`，并在优化后记录 `ir_procs`、`ir_insts`、`ir_data_bytes`、`ir_const`、`ir_lea`、`ir_load`、`ir_store`、`ir_alloca` 及 `lir_bytes`。

---

## 二、三大瓶颈修复与优化前后总览（编译 `src/driver/cli.lain --opt`）

针对首轮 Trace 定位出的三大瓶颈已完成修复：
1. **`c99_emit` 缓冲写（`src/driver/pipeline.lain`）**：为 `FileSink` 增加 **256 KB 用户态写缓冲区**，将数百万次零碎系统调用压缩为数十次批量写入；
2. **打通 `prune_unreachable` 与 `dedup_procs` 压缩（`src/kernel/ir/model.lain`、`src/kernel/ir/opt/reach.lain`）**：修复 `find_proc` 对 `Ref(Proc)` 链式字段访问未解引用导致 `prune_unreachable` 恒早退的 Bug，并在 `dedup_procs` 后即时压缩剔除合并后的冗余副本；
3. **减少 `opt_procs` 瞬时堆分配（`src/kernel/ir/opt/{mem2reg,gvn,axiom,prop}.lain`）**：在进入各 Pass 分配多个 `Vec::filled(vc + 1, ...)` 前增加轻量早退条件（无 `Load` 跳过 `mem2reg`、无 `Assume` 且无 `axioms` 跳过 `axiom_proc`、指令过短直接返回）。

### 优化前后端到端对比

| 指标 | C99 修复前 | C99 修复后 | 变化 | LIR 修复前 | LIR 修复后 | 变化 |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: |
| **墙钟总耗时 (`wall_ms`)** | 6,919 ms | **750 ms** | **-89.2% (9.2x)** | 754 ms | **726 ms** | **-3.7%** |
| **进程 CPU 时间 (`cpu_ms`)** | 7,093 ms | **843 ms** | **-88.1% (8.4x)** | 890 ms | **875 ms** | **-1.7%** |
| **`c99_emit` / `lir_emit`** | 6,163.8 ms | **41.4 ms** | **-99.3% (148.7x)** | 26.6 ms | **17.9 ms** | **-32.8%** |
| **峰值 RSS (`peak_rss_kb`)** | 136,928 KB | 137,028 KB | 持平 (~133.8 MB) | 137,044 KB | 137,076 KB | 持平 |
| **累计堆分配 (`heap_alloc_kb`)** | 981,006 KB | **798,779 KB** | **-18.6%** | 770,387 KB | **643,629 KB** | **-16.5%** |
| **堆分配次数 (`alloc_calls`)** | 776,832 | **428,790** | **-44.8%** | 558,812 | **314,979** | **-43.6%** |
| **`ir_procs`** | 4,843 | **1,548** | **-68.0%** | 4,838 | **1,566** | **-67.6%** |
| **`ir_insts`** | 326,131 | **206,119** | **-36.8%** | 336,692 | **213,928** | **-36.5%** |
| **输出产物体积** | 10,356,316 B | **6,555,781 B** | **-36.7%** | 1,637,709 B | **1,102,042 B** | **-32.7%** |

---

## 三、修复后分阶段耗时与资源分布（C99 `--opt` 模式，`wall_ms=750`）

| 阶段 | 耗时 (`us`) | 占比 | 阶段结束 RSS (`KB`) | 峰值 RSS (`KB`) | 累计 CPU (`us`) | 累计堆分配 (`KB`) |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: |
| `loader` | 36,125 | 4.82% | 4,504 | 5,792 | 46,875 | 12,942 |
| `read` | 19,113 | 2.55% | — | — | — | — |
| `expand` | 54,235 | 7.23% | — | — | — | — |
| `parse` | 42,415 | 5.66% | — | — | — | — |
| **`sema`** | **394,398** | **52.59%** | **71,708** | **137,028** | 562,500 | 234,903 |
| `lower` | 38,405 | 5.12% | — | — | — | — |
| `verify` | 9,297 | 1.24% | — | — | — | — |
| `opt` 合计 | 90,496 | 12.07% | 46,232 | 137,028 | 796,875 | 791,841 |
| └─ `opt_prune_1` (`4843 -> 2273`) | 6,680 | 0.89% | — | — | — | — |
| └─ `opt_procs` (`2273` procs) | 73,259 | 9.77% | — | — | — | — |
| └─ `opt_inline` | 1,144 | 0.15% | — | — | — | — |
| └─ `opt_icf` (合并 `473` procs) | 7,335 | 0.98% | — | — | — | — |
| └─ `opt_prune_2` (`-> 1548`) | 2,077 | 0.28% | — | — | — | — |
| `c99_emit` (`6.56 MB`) | 41,447 | 5.53% | 45,608 | 137,028 | 843,750 | 798,779 |

---

## 四、修复后 IR 指令规模分布

| 指标 | C99 模式 (`--opt`) | LIR 模式 (`--target lainvm --opt`) |
| :--- | ---: | ---: |
| `ir_procs` | 1,548 | 1,566 |
| `ir_insts` | 206,119 | 213,928 |
| `ir_data_bytes` | 32,266 | 32,245 |
| `ir_const` (`Const 0` 占位 = 0) | 16,392 (7.95%) | 16,486 (7.71%) |
| `ir_lea` | 51,038 (24.76%) | 57,497 (26.88%) |
| `ir_load` | 35,398 (17.17%) | 35,807 (16.74%) |
| `ir_store` | 43,364 (21.04%) | 43,890 (20.52%) |
| `ir_alloca` | 11,586 (5.62%) | 11,822 (5.53%) |

---

## 五、当前新画像与下一步优化建议

1. **主要耗时已转移至 `sema`（394.4 ms，占 52.6%）**：
   - `c99_emit` 降至 **41.4 ms（5.5%）** 后，`sema` 成为绝对最大头，同时也贡献了 **137.0 MB 峰值 RSS**（`71.7 MB` 阶段结束常驻内存）。下一步如需把全量自编译压进 `300 ms` 级，重点应放在 `sema` 符号表/类型查找热路径与局部 Arena 复用。
2. **`opt` 阶段仍有 ~557 MB 临时堆周转（`234.9 MB -> 791.8 MB`）**：
   - 虽已通过早退把堆分配次数从 `77.7 万` 降至 `42.9 万`，但中大型函数上的 `mem2reg` / `gvn` / `prop` 仍为每个 `Proc` 反复分配和释放 `Vec`；若为 `opt_procs` 每个工作线程复用一组 scratch `Vec` 缓冲，可进一步把累计分配压低一个数量级。
3. **`opt_inline` 仅耗时 1.1 ms**：
   - 目前 `inline.lain` 第 9 行存在链式 `p.insts.get_ref(n - 1).op` 问题（与此前 `find_proc` 相同），后续修复后可进一步评估内联收益与体积权衡。
