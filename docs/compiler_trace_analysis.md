# Lain 编译器 Trace 与资源占用分析报告

> 采集基线：`lainc_stage2.exe`（Windows x64，自举编译器源码 `src/driver/cli.lain` 全量自编译，`--opt` 模式）  
> 采集方式：`--trace <file.json> --bench`（Chrome Tracing `X` Span + `C` Counter + OS `GetProcessTimes` / `K32GetProcessMemoryInfo` / `std::mem` 堆分配统计）

---

## 一、Trace 与 Bench 机制升级

本次完善了编译器的可观测性基础设施：

1. **OS 进程级 CPU 与内存采样（`std/os.lain`）**：
   - 新增 `os::ProcStats { rss_kb, peak_rss_kb, cpu_us }` 与 `os::proc_stats()`；
   - Windows 走 `GetProcessTimes` + `K32GetProcessMemoryInfo`；Linux 走 `getrusage(RUSAGE_SELF)`；LainVM 返回零值以保持无外部依赖。
2. **堆分配统计（`std/mem.lain`）**：
   - 在 `alloc_bytes` / `free_bytes` 中累计 `alloc_bytes_total()`、`alloc_calls_total()`、`free_calls_total()`。
3. **Trace 采样与 `--bench` 摘要（`std/diag/trace.lain`、`src/kernel/ir/opt.lain`、`src/driver/pipeline.lain`、`src/driver/cli.lain`）**：
   - 事件缓冲扩容至 `8192`；新增 `trace::sample_resources()` 在各关键阶段打点 `rss_kb`、`peak_rss_kb`、`cpu_us`、`heap_alloc_kb`；
   - 优化管线细分为 `opt_prune_1`、`opt_procs`、`opt_inline`、`opt_icf`、`opt_prune_2`；
   - `opt` 完成后自动记录 `ir_procs`、`ir_insts`、`ir_data_bytes`、`ir_const`、`ir_lea`、`ir_load`、`ir_store`、`ir_alloca` 及产物大小 `lir_bytes`；
   - 新增 CLI 参数 `--bench`，在编译结束时输出完整耗时、CPU、内存与 IR 统计表（可与 `--trace <file.json>` 联动导出 Perfetto/Chrome Tracing JSON）。

---

## 二、端到端总览（编译 `src/driver/cli.lain --opt`）

| 指标 | C99 后端 (`--opt --out`) | LIR 后端 (`--target lainvm --opt --emit-lir`) |
| :--- | ---: | ---: |
| **墙钟总耗时 (`wall_ms`)** | **6,919 ms** | **754 ms** |
| **进程 CPU 时间 (`cpu_ms`)** | **7,093 ms** | **890 ms** |
| **峰值常驻内存 (`peak_rss_kb`)** | **136,928 KB (~133.7 MB)** | **137,044 KB (~133.8 MB)** |
| **退出前常驻内存 (`rss_kb`)** | **15,308 KB (~15.0 MB)** | **14,804 KB (~14.5 MB)** |
| **累计堆分配 (`heap_alloc_kb`)** | **981,006 KB (~958.0 MB)** | **770,387 KB (~752.2 MB)** |
| **堆分配 / 释放次数** | `776,832` / `724,068` | `558,812` / `515,936` |
| **输出产物体积** | **10,356,316 B (~9.88 MB)** | **1,637,709 B (~1.56 MB)** |
| **Trace JSON 大小** | **3,750 B** | — |

---

## 三、分阶段耗时与资源爬坡（C99 `--opt` 模式）

| 阶段 | 耗时 (`us`) | 占比 | 阶段结束 RSS (`KB`) | 峰值 RSS (`KB`) | 累计 CPU (`us`) | 累计堆分配 (`KB`) |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: |
| `loader` | 33,705 | 0.49% | 4,400 | 5,728 | 46,875 | 12,930 |
| `read` | 18,815 | 0.27% | — | — | — | — |
| `expand` | 53,275 | 0.77% | — | — | — | — |
| `parse` | 41,682 | 0.60% | — | — | — | — |
| `sema` | 423,232 | 6.12% | **72,144** | **136,928** | 546,875 | 239,226 |
| `lower` | 39,277 | 0.57% | — | — | — | — |
| `verify` | 9,181 | 0.13% | — | — | — | — |
| `opt` 合计 | 109,998 | 1.59% | 56,600 | 136,928 | 968,750 | **970,531** |
| └─ `opt_prune_1` | 3 | 0.00% | — | — | — | — |
| └─ `opt_procs` | 97,762 | 1.41% | — | — | — | — |
| └─ `opt_inline` | 1,780 | 0.03% | — | — | — | — |
| └─ `opt_icf` (合并 1,775 procs) | 10,449 | 0.15% | — | — | — | — |
| └─ `opt_prune_2` | 3 | 0.00% | — | — | — | — |
| **`c99_emit`** | **6,163,849** | **89.09%** | 55,768 | 136,928 | 7,093,750 | 981,006 |

> 在 LIR 模式下，`lir_emit` 仅耗时 **26,597 us (~26.6 ms)**，因此整套前端 + 验证 + 全量 IR 优化 + LIR 序列化总计仅需 **754 ms**。

---

## 四、IR 指令规模分布（经 `dce` 压缩 + 真 `SROA` + `ICF` 优化后）

| 指标 | C99 模式 (`--opt`) | LIR 模式 (`--target lainvm --opt`) |
| :--- | ---: | ---: |
| `ir_procs` | 4,843 | 4,838 |
| `ir_insts` | 326,131 | 336,692 |
| `ir_data_bytes` | 40,882 | 40,864 |
| `ir_const` (`Const 0` 占位 = 0) | 25,085 (7.69%) | 25,901 (7.69%) |
| `ir_lea` | 82,660 (25.35%) | 91,518 (27.18%) |
| `ir_load` | 59,385 (18.21%) | 59,661 (17.72%) |
| `ir_store` | 69,056 (21.17%) | 69,514 (20.65%) |
| `ir_alloca` | 15,801 (4.85%) | 16,022 (4.76%) |

---

## 五、关键瓶颈诊断与后续优化方向

1. **`c99_emit` 占总耗时 89.1%（6.16s / 6.92s）**：
   - `c99_emit` 本身仅新增 `10.5 MB` 堆分配，却消耗了 `6.16s` CPU 时间，原因在于生成 `10.36 MB` C99 源码时对小片段文本高频调用 `FileSink`（直接落盘系统调用 `WriteFile` / `write`）。为 `FileSink` 或 `c99` 输出增加 64KB~256KB 用户态写缓冲区，预计可将 C99 编译总耗时从 ~7s 压到 ~1s 级别。
2. **`opt` 阶段产生 ~731 MB 瞬时堆周转（`239 MB -> 970 MB`）**：
   - `opt_procs` 与 `lower` 在 4,800+ 个 `Proc` 上多轮执行 `mem2reg` / `gvn` / `prop` / `licm`，每个函数独立频繁 `Vec::filled` / `Vec::new` / `deinit`，导致短时间内产生大量 `alloc`/`free`。改为复用每线程的 scratch `Vec` 工作区或 Arena 分配器，可显著降低分配器压力。
3. **`opt_prune_2` 未回收 `opt_icf` 合并的 1,775 个死函数**：
   - `opt_icf` 成功将 `1,775` 个同构泛型函数重定向到规范副本，但 `opt_prune_1` / `opt_prune_2` 仅耗时 `3 us` 即早退（`ir_procs` 仍为 `4,843`）。原因是未指定有效入口符号时 `prune_unreachable` 的 `work` 队列为空即早退，或 `cli.lain` 中 `main` 符号查找未命中；打通 `prune_unreachable` 对已死单态副本的回收后，`ir_procs` 与产物大小还可再降 ~35%。
4. **内存峰值集中在 `sema`（136.9 MB Peak RSS）**：
   - `sema` 结束时常驻内存 `72.1 MB`、峰值 `136.9 MB`，是编译器内存占用的最高点，后续可通过紧凑化 HIR/AST 节点与减少类型表冗余进一步压低峰值。
