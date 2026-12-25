# Lain-Lang 统一架构演进与零兼容硬切实施计划

> **基线提交**：`26e6fa8` (`master`)  
> **更新日期**：2026-12-25  
> **文档定位**：Single Source of Truth，合并 **Staged Context 全栈闭环（Phase A–E）** 与 **循环/向量化/无别名零兼容硬切 RFC（Phase F）**。  
> **当前门禁状态**：`tests/runner.lain` 达成 `passed=49, failed=0, skipped=0`，`stage2.c == stage3.c` 字节级不动点通过。

---

## 1. 总体架构哲学与四条零兼容红线

### 1.1 四条正交架构轴

| 轴 | 机制 | 核心职责 | 硬约束 |
|---|---|---|---|
| **运行时能力边界** | `@{}`（`dyn Sig` 16B） | 承载外部世界端口（分配器、时钟、日志、随机数、文件系统、网络、执行器） | 100% 纯 PMR：容器不随分配器/策略分裂类型 |
| **编译期策略与见证** | `?{}`（`Policy` / `Kernel`） | 单态化期做零开销折叠、DCE 与静态向量核内联 | 热循环禁止逐元素虚调用与 `call_indirect` |
| **静态控制流通道** | `!{}`（由 `Policy::Effects` 派生） | 统一承载 Value / Error / Stopped / Blocking 通道 | 默认路径（`TrapOom`、`Unstoppable`、`InfoLevel`）折叠为 `!{}` |
| **确定性循环与 SIMD** | 唯一 `loop` + `#vec<W, T>` + `std::algo` | 显式区分串行状态机与无跨迭代依赖批量计算 | 编译器内核不做 Borrow Checker、逃逸分析、全局 AliasAnalysis 或自动向量化 |

### 1.2 零兼容硬切红线（初创期绝不留历史包袱）
1. **Parser 绝不同时存在新旧语法**：直接砍掉 `for`、`while` 和裸 `=` 赋值，只保留 `let` / `let mut` / `:=`（含并行赋值）与唯一循环原语 `loop`，不写任何废弃分支或兼容开关。
2. **LAINIR 绝不并存两套 SIMD**：用泛化 `#vec<W, T>`（12 个核心指令）直接替换现有 `Simd(u8, 16)` / `HirSimdOp` 特化路径。
3. **向量化零 Meta 宏**：全部通过纯标准库算法库 `std/algo.lain` + `?{}` 静态见证完成，不往 Lain-VM 宏系统塞类型推导器。
4. **自举靠桥接不靠兼容**：利用 `lainc_prev` → `lainc_bridge` → `lainc_stage2 == stage3` 完成 Flag-Day 硬切，切完即删桥接产物。

---

## 2. 已完成基线回顾（Phase A / B / C）

| 阶段 | 提交 | 已落地内容与验收结果 |
|---|---|---|
| **Phase A（Stage 2.0）** | `1359bb0` | `witness.lain` 加固对象安全校验（拦截非首参/返回值 `Self` 与方法 `@{}`）；新增 `tests/fail/21..24` 与 `tests/staged_context.lain`。 |
| **Phase B（Stage 2.1 + 2.2）** | `942c53c`, `2803c33` | `std/mem.lain` 落地 `RawAllocSig`（16B）、`OomPolicy`（`TrapOom`/`FallibleOom`）、Staged `allocator`/`temp_allocator`；`ThinVecHdr` 32B、`Vec` 48B；`x64.lain` 清理 25 处 `!{ OomErr }`；新增 `tests/staged_mem.lain` 并刷新 `bootstrap/lainc.lir`。 |
| **Phase C.1** | `f24359c` | 落地 `std/time.lain`（`ClockSig`/`OsClock`/`FakeClock`/`WaitPolicy`）、`std/log.lain`（`LogSinkSig`/`MemLogSink`/`FieldSink`/`LogPolicy`/惰性 DCE）、`std/rng.lain`（`RngSig`/`SplitMix64`）、`tests/staged_env.lain`；顺手修复 `witness.lain` `Path` 首段 `Self` 误判与 `emit.lain` `call_indirect` 聚合返回 sret bug（`runner` 47/47，自举不动点通过）。 |
| **Phase C.2** | `26e6fa8` | 落地 `std/fs.lain`（`RawFsSig`/`OsFs`/`MemFs`）、`std/net.lain`（`IoStep`/`NetBlocking`/`RawNetSig`/`IoPolicy`/`LoopbackNet`）；清理 `std/{bytes,os,fs}` 残余 `!{ OomErr }`；新增 `tests/staged_io.lain`（`runner` 49/49 通过）。 |

---

## 3. 全仓现状摸底快照（基于 `26e6fa8`）

1. **Context ABI 与降级触点**：
   - `src/frontend/ast/parser.lain:149,883`：已有 `parse_attrs`（`#[...]`）与 `parse_context_decl`。
   - `src/frontend/sema/ctx.lain:87,123` & `type_ops.lain:132,201`：`FnPtrInfo` 已内置 `fn_ptr_ctxs` 与 `ctx_explicit`。
   - `src/frontend/sema/types.lain:2284`：当前所有 `context` 统一生成 `_tls_ctx_v`/`_tls_ctx_i` 全局段，`c99.lain:230` 降为 `static _Thread_local`。
   - **关键结论**：在 Sema/HIR 阶段将 `#[ctx(param)]` 展开为末尾隐藏参数，C99 / x64 / LLVM 三后端零改动即可获得寄存器传参与多线程隔离。
2. **`std/async/execution.lain` 编译器强依赖（7 处）**：
   - `src/backend/c99.lain`、`src/frontend/lower/emit.lain`、`src/kernel/ir/opt.lain`、`src/kernel/ir/opt/reach.lain`、`src/kernel/ir/verify.lain`、`src/driver/pipeline.lain`、`std/process.lain` 依赖 `PoolScheduler` / `InlineScheduler` / `bulk` / `sync_wait`。重构 Phase D.1 时需同步迁移这些调用点，避免破坏自举与多核并行。
3. **SIMD 现有触点（范围极紧凑）**：
   - `std/simd.lain` 目前仅 7 个 `u8x16` intrinsic（`splat/load/eq_mask/and/or/xor/ctz`）加标量结构体 `f32x4`/`f64x2`/`i64x2`。
   - `src/` 内部触点集中在 `intrinsics.lain`(23)、`c99.lain`(11)、`x64.lain`(10)、`hir.lain`(7)、`emit.lain`(5)、`codec.lain`(5)、`types.lain`(4)、`model.lain`(1)。
4. **全仓循环迁移基数（`std/` + `src/`）**：
   - `while`：399 处；`for`：722 处（合计 ~1,121 处），适合在 Phase F.2 Flag-Day 一次性重写并做代码纯化审计。

---

## 4. 关键工程契约与设计细则

### 4.1 Idea 溯源（语言与 IR 设计依据）
- **绑定与修改分离（CPL, 1963）**：`let x =` 永远为不可变 SSA 绑定；`let mut x =` 显式声明可变槽；`:=` 专用于写入副作用并支持并行赋值 `a, b := b, a + b`。
- **循环拓扑二分（Scheme, 1975 / SISAL, 1983 / APL, 1962）**：唯一 `loop (s0 = init0, ...)` 表达串行状态机；无跨迭代依赖批量计算交由标准库向量算法库。
- **契约式无别名与向量化（Fortran `DO CONCURRENT` + 安全兜底）**：不采用静默 UB，Debug 模式在循环外插入重叠断言，Release 零开销信任，可选 `.RuntimeCheck`。
- **双 Arena 与冲突避让（Handmade / Ryan Fleury / Jai / Odin）**：`allocator`（返回/持久区）+ `temp_allocator`（Scratch 临时区），通过双槽位 `acquire_scratch(conflict)` 杜绝同源误清。

### 4.2 必须锁死的 6 条硬细则
1. **`#[ctx(param)]` 必须前置到并发原语之前**：否则 worker 线程读到默认全局 TLS，会导致多线程并发与 DST 串线。
2. **带 `#[ctx(param)]` 的函数严禁隐式退化为裸 `Fn(...)`**：在 `type_ops.lain` 的 `fn_ptr_compat` / `fn_matches_ptr` 拦截，防参数寄存器错位。
3. **并发线性资源零泄露**：`when_all2` / `with_task_group` 栈上 `Frame` 必须用 `Uninit(T)` + `init_at`/`drop_at` + `AtomicU64`（Release/Acquire）精确跟踪 `has_va`/`has_vb`，在 Error/Stopped 退出前先 join 再 drop 已产出线性值。
4. **向量算法热循环零 `call_indirect` + 栈缓冲尾块**：
   - 预置融合算子（`dot`、`sum_sq`、`scale`、`axpy`、`fma_slice`、`clamp`、`min_val`、`max_val`）零回调；
   - 块级骨架（`map_chunks`、`zip2_chunks`、`zip3_chunks`、`reduce_chunks`）通过 `?{ K: VecKernel(T, W) }` 编译期静态单态化；
   - 尾部不足 `W` 个元素拷入栈上 `Array(T, W)`（空余通道填首元素或单位元防除零/NaN），喂给**同一个向量核**算一次再写回前 `rem` 项，核函数只需写一遍。
5. **重叠断言必须放行原地更新**：Debug 模式允许 `dst.ptr == src.ptr`（合法原地操作如 `scale(a, a, k)`），仅拦截错位部分重叠 `0 < abs(dst.ptr - src.ptr) < n * sizeof(T)`。
6. **浮点归约的非比特确定性声明**：`reduce` / `sum_sq` / `dot` 允许跨宽度（`W=1/4/8`）重排，测试套件对浮点归约采用误差容忍断言，不干扰整数与确定性逻辑的三端 parity。

---

## 5. 统一分阶段实施路线（无返工、全自举闭环）

执行顺序：**Phase D.0 → Phase D.1 → Phase D.2 → Phase F.1 → Phase F.2 → Phase F.3**。每个阶段独立验证并做原子提交。

### Phase D.0：`#[ctx(param)]` / `#[ctx(tls)]` 隐藏参数 ABI（前置）
- **AST / Parser**（`src/frontend/ast/model.lain`、`parser.lain`）：
  - 扩展 `parse_attrs` 支持 `#[ctx(param)]` / `#[ctx(tls)]`；`ContextDecl` 增加 `abi_mode: u8`（`0 = tls`, `1 = param`）。
  - 首批划分：
    - `#[ctx(param)]`：`allocator`、`temp_allocator`、`clock`、`rng`（及后续 `exec`）。
    - `#[ctx(tls)]`：`logger`、`fs`、`net`（及后续 `io_exec`、`cpu_exec`、`cli_env` 等）。
- **Sema / HIR**（`src/frontend/sema/{ctx,types,hir,checker,consts,type_ops}.lain`）：
  - `ContextDefInfo` 记录 `abi_mode`；`param` 模式不分配 `_tls_ctx_*` 全局段。
  - `HirFn` 记录有序 `param_ctxs`（按 `cidx` 升序）；Sema 为声明了 `param` 上下文的函数在末尾自动追加隐藏 `HirParam`/`HirLocal`。
  - 调用点自动补齐对应实参：优先取当前 `ContextBlock` 局部槽位 → 次选透传外层隐藏参数 → 最次求值 `default_expr`。
  - `type_ops.lain` 严禁带 `param` 上下文的函数隐式转为无该上下文的 `Fn(...)`。
- **Lowering**（`src/frontend/lower/emit.lain`）：
  - `HirContextRead` 对 `param` 模式直接读局部参数槽位；`HirContextBlock` 零 TLS save/restore。
- **验收门禁**：
  - 新增负向测试 `tests/fail/25_ctx_param_fnptr.lain` 与正向测试 `tests/ctx_param_abi.lain`（校验无 `_tls_` 读写、嵌套恢复、多线程不串线）。
  - 跑通全量 `tests/runner.lain` + `stage2.c == stage3.c` 自举不动点。

### Phase D.1：双 Arena 分配器家族 + `std/async/execution.lain` 三通道并发 + 全栈 DST
- **双 Arena 与分配器家族**（`std/mem.lain`）：
  - 全部实现 `RawAllocSig`（16B，纯 PMR）：
    - 底层：`PageAllocator`、`FixedBufferAllocator`。
    - 生命周期：`Arena`（已有）、`RingAllocator`、`PoolAllocator`、`SysAlloc`（已有）。
    - 组合包装：`DebugAllocator`（泄漏/UAF 检测，Release 折叠为零开销）、`StackFallbackAllocator`（小块栈分配，溢出回退上游 `dyn RawAllocSig`）。
  - 线程级双 Scratch 槽位（`scratch_a` / `scratch_b`）+ `mem::acquire_scratch(conflict: dyn RawAllocSig) -> ScratchGuard`（自动避开同源 Arena，退出 `drop` 仅回滚 marker）。
- **一等执行域与直写并发原语**（`std/async/execution.lain`）：
  - 定义 `Stopped = effect { op stopped() -> Never; };`。
  - 定义纯 `!{}` 对象安全 `ExecSig`（`spawn(Mut(Self), Mut(u8), Fn((Mut(u8)) -> ())) -> bool`、`is_stopped(Ref(Self)) -> bool`）与 `StopPolicy`（`Unstoppable` / `Cancellable`）。
  - 声明三个一等执行域上下文：`#[ctx(param)] pub context exec`、`#[ctx(tls)] pub context io_exec`、`#[ctx(tls)] pub context cpu_exec`。
  - 实现 `on_cpu` / `on_io`（栈上 `RoutedExec { target, cancel_src }`，切换调度池同时保留外层取消链）。
  - 实现直写原语：`when_all2`（栈上 `Frame` + `Uninit(T)` + `has_va`/`has_vb` Release/Acquire + `ChildExec`）、`with_task_group`（动态扇出走 `@{ allocator }`）、`with_timeout(ms, body)`（对接 `@{ clock }`）、`DeterministicExec`（可重放单线程调度器）。
  - 同步迁移编译器内部 7 处 `execution::bulk` / `sync_wait` 调用点。
- **验收门禁**：
  - 新增 `tests/dual_arena.lain`（双槽冲突避让 + 各分配器行为 + `DebugAllocator` 零泄漏）。
  - 新增 `tests/staged_dst.lain`：
    1. `when_all2` 竞争场景：A 产出线性资源、B 报错/超时，验证 A 被准确 `drop_at` 且主线程收到 Error/Stopped；
    2. 全栈确定性仿真测试（DST）：同时注入 `DebugAllocator` + `DeterministicExec` + `FakeClock` + `MemFs` + `MemLogSink` + `SplitMix64`，零真实磁盘/等待/内存泄露。
  - 跑通全量 `tests/runner.lain` + 自举不动点 + 刷新 `bootstrap/lainc.lir`。

### Phase D.2：跨 ABI 自动桥接收口
- **编译器改动**（`src/frontend/sema/`、`src/frontend/lower/emit.lain`、`src/backend/c99.lain`）：
  - Lain 函数传给 `extern "C"` 裸回调时，自动在调用点同步所需 `param` context 到过渡 TLS 槽并生成纯 C ABI trampoline。
  - `#[export]` 导出函数入口自动从 TLS 装填所需 `#[ctx(param)]` 参数。
- **验收门禁**：
  - 核查默认 `TrapOom` / `Unstoppable` / `InfoLevel` 下生成的 C99/LIR 无多余 `OomErr` 分支、`is_stopped` 轮询或 `debug` 格式化调用。
  - 跑通全量 `tests/runner.lain` + `stage2.c == stage3.c` 自举不动点 + 刷新 `bootstrap/lainc.lir`。

### Phase F.1：LAINIR `#loop` 与 `#vec<W, T>` 12 原语 + 双后端硬切
- **LAINIR 模型与编解码**（`src/kernel/ir/model.lain`、`builder.lain`、`codec.lain`、`verify.lain`）：
  - 新增 `#loop`（含可选 `[indep]` 标记）与定长向量类型 `#vec<W, T>`（`T ∈ {u8, i32, u32, i64, u64, f32, f64}`，`W ∈ {2, 4, 8, 16, 32}`）。
  - 直接替换旧 `Simd` / `HirSimdOp` 特化为 **12 个核心向量原语**：
    - 内存：`#vload<W, T>`、`#vstore<W, T>`（支持可选 `[align N]`）
    - 通道：`#vsplat<W, T>`、`#vextract`、`#vinsert`
    - 算术与掩码：`#vadd`、`#vsub`、`#vmul`、`#vdiv`、`#vfma`、`#vbit_{and,or,xor}`、`#vcmp.<pred>`、`#vselect`
    - 横向归约：`#vreduce_add`、`#vreduce_min`、`#vreduce_max`
  - 确立所有 `#atomic_*` / `#fence` 为不透明屏障。
- **双后端落地**：
  - **C99 后端**（`src/backend/c99.lain`）：`#vec<W, T>` 映射为 Clang/GCC `vector_size` 扩展（标量回退）；`#vload/#vstore` 走 `memcpy`（零严格别名 UB）；`#loop [indep]` 输出 `#pragma ivdep`。
  - **原生 x64 后端**（`src/backend/x64.lain`）：XMM/YMM 寄存器接入，`vmovups`/`vmovaps`、`vaddps`/`vfmadd213ps`/`vblendvps` 与固定 SSE2/AVX2 归约模板。
- **标准库同步硬切**：
  - 重写 `std/simd.lain`（直接暴露泛化 `Vec(T, W)` 与 `target::vec_lanes(T)`），迁移 `std/bytes.lain` 到新原语，彻底删除旧 `simd_*_u8x16` 特化。
- **验收门禁**：跑通全量 `tests/runner.lain` + `stage2.c == stage3.c` 自举不动点 + 刷新 `bootstrap/lainc.lir`。

### Phase F.2：语法 Flag-Day 零兼容硬切（`let`/`let mut`/`:=`/唯一 `loop`，砍 `for` 与 `while`）
采用**两步自举桥接**，Parser 零兼容分支：
1. **冻结旧编译器**：复制当前通过不动点的编译器为 `build/lainc_prev.exe`。
2. **硬切前端（此时 `src/` 仍为旧语法）**：
   - 在 `src/frontend/ast/{model,parser}.lain`、`src/frontend/sema/{checker,stmt_check,ownership,hir}.lain` 中：
     - **直接删除 `for`、`while` 和裸 `=` 赋值语句**；
     - 落地 `let x = ...`（不可变 SSA 绑定）、`let mut x = ...`（显式可变槽）、`x := ...`（唯一写入语句，含字段/下标/解引用与并行赋值 `a, b := b, a + b`）；
     - 收口唯一循环原语 `loop (s0: T0 = init0, ...) { ... continue (...); ... break res; }` 与无状态 `loop { ... }`，直降 LAINIR `#loop`。
   - 用 `build/lainc_prev.exe` 编译当前 `src/` → 产出过渡桥接编译器 **`build/lainc_bridge.exe`**（旧语法编成，但**只接受新语法**）。
3. **全仓 Flag-Day 重写 + 代码质量大扫除**：
   - 一次性迁移 `std/`、`src/`、`tests/`、`examples/`（约 399 处 `while` + 722 处 `for` + 全部可变绑定/赋值）。
   - 顺手将大量伪可变 `let x = 0; if ... { x = ... }` 纯化为 `let x = if ... { ... } else { ... }`，将循环携带状态收拢进 `loop (...)` 头部。
4. **自举收口与销毁桥接**：
   - 用 `build/lainc_bridge.exe` 编译新语法 `src/` → 产出 `build/lainc_stage2.exe`。
   - 用 `build/lainc_stage2.exe` 再编译 `src/` → 校验 **`stage2.c == stage3.c` 字节级不动点**。
   - 刷新 `bootstrap/lainc.lir`，删除临时 `build/lainc_prev.exe` 与 `build/lainc_bridge.exe`。
- **验收门禁**：全仓零 `for`/`while`/旧赋值残留，新增不可变绑定写入负向测试，全量 `tests/runner.lain` 100% 通过。

### Phase F.3：纯标准库向量算法库（`std/algo.lain`）与基准验收
- **核心实现**（`std/algo.lain`，零 Meta 宏）：
  - **预置融合算子**：`dot`、`sum_sq`、`scale`、`axpy`、`fma_slice`、`clamp`、`min_val`、`max_val`。
  - **通用块级骨架**：`map_chunks`、`zip2_chunks`、`zip3_chunks`、`reduce_chunks`（通过 `?{ K: VecKernel(T, W) }` 编译期静态单态化，保证热循环 0 次 `call_indirect`）。
  - **栈缓冲尾块**：主循环按 `W = target::vec_lanes(T)` 步进，尾部不足 `W` 项走栈上 `Array(T, W)` 喂给同一向量核。
  - **重叠策略**：`OverlapPolicy`（默认 `DebugAssert`：放行 `dst.ptr == src.ptr`，拦截错位部分重叠；可选 `RuntimeCheck`、`Trust`）。
- **全仓向量化收割**：将 `std/` 与 `src/` 中无跨迭代依赖的批量 `loop` 替换为 `algo::*`。
- **基准与最终验收**：
  - 新增 `tests/vec_algo.lain`（含 Debug 错位重叠断言、原地更新、非对齐长度尾块、浮点误差容忍校验）。
  - 新增 3 项基准：`dot_f32`、`normalize_f32`、`image_blend_u8`，核查生成 C99 与 x64 汇编确认热循环无 `call_indirect`、无冗余别名检查、直接发射向量指令。
  - 完成最终全量 `tests/runner.lain`、`stage2.c == stage3.c` 字节级不动点并刷新 `bootstrap/lainc.lir`。

---

## 6. 进度总表

- [x] **Phase A（Stage 2.0）**：前端对象安全边界加固 + `tests/fail/21..24` + `tests/staged_context.lain`（`1359bb0`）
- [x] **Phase B（Stage 2.1 + 2.2）**：`std/mem` + `thin_vec`/`vec`/`map` + `x64.lain` 去 `OomErr` + `tests/staged_mem.lain` + `bootstrap/lainc.lir`（`942c53c`, `2803c33`）
- [x] **Phase C.1**：`std/time` + `std/log` + `std/rng` + `tests/staged_env.lain` + `witness.lain`/`emit.lain` 修复（`f24359c`）
- [x] **Phase C.2**：`std/fs` + `std/net` + 清理 `std/{fs,bytes,os}` `OomErr` + `tests/staged_io.lain`（`26e6fa8`）
- [x] **Phase D.0**：`#[ctx(param)]` / `#[ctx(tls)]` 隐藏参数 ABI + `Fn(...)` 边界锁死 + `tests/fail/25_ctx_param_fnptr.lain` + `tests/ctx_param_abi.lain`（`runner` 52/52，`stage2.c == stage3.c` 不动点通过）
- [x] **Phase D.1**：双 Arena 冲突避让与分配器家族 + `std/async/execution.lain` 三通道并发 + 全栈 DST（`tests/dual_arena.lain`, `tests/staged_dst.lain`，`runner` 56/56，`stage2.c == stage3.c` + `bootstrap/lainc.lir` 刷新）
- [x] **Phase D.2**：`extern "C"` / `#[export]` 跨 ABI 自动桥接 + 零开销折叠核查 + 自举刷新（`tests/ctx_abi_bridge.lain`，`runner` 58/58，`stage2.c == stage3.c` + `bootstrap/lainc.lir` 刷新）
- [x] **Phase F.1**：LAINIR `#loop` + `#vec<W, T>` 12 原语 + C99/x64 双后端硬切 + 重写 `std/simd.lain`（`tests/simd_vec.lain`，`runner` 60/60，`stage2.c == stage3.c` + `bootstrap/lainc.lir` 刷新）
- [x] **Phase F.2**：语法 Flag-Day 零兼容硬切（`let`/`let mut`/`:=`/唯一 `loop`，砍 `for` 与 `while`）+ 全仓纯化大扫除 + 两步自举收口（`tests/fail/26_immutable_let_assign.lain`, `tests/f2_syntax.lain`，`runner` 63/63，`stage2.c == stage3.c` + `bootstrap/lainc.lir` 刷新）
- [x] **Phase F.3**：纯标准库向量算法库 `std/algo.lain`（栈缓冲尾块 + 原地放行重叠断言）+ `dot_f32`/`normalize_f32`/`image_blend_u8` 基准与终局验收（`tests/vec_algo.lain`, `examples/vec_bench.lain`，`runner` 66/66，`stage2.c == stage3.c` + `bootstrap/lainc.lir` 刷新）
