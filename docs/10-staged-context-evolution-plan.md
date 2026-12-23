# Lain-Lang Staged Context 演进实施计划与全仓调研

> **基线提交**：`2803c33` (`master`, 已推送至 `origin/master`)  
> **创建日期**：2026-12-24  
> **前置已完成**：Phase A（`1359bb0`）与 Phase B（`942c53c`、`2803c33`），全量 `tests/runner.lain` 达成 `passed=45, failed=0, skipped=0`，自举固定点 `stage2.c == stage3.c`（SHA-256 `37B225A05F3E36FED8390CFB6A685678873F8E2CA890297A1B09EF69F7364404`），`bootstrap/lainc.lir` 已刷新。

---

## 1. 总体架构目标

以已落地的 16 字节胖指针 `dyn Sig` 与 `pub context ... ?{} !{}` 糖为底座，将 Lain 的三条正交轴彻底闭环：

| 轴 | 语法 | 职责 | 约束 |
|---|---|---|---|
| **运行时能力边界** | `@{}` | 用纯 `!{}`、对象安全的 `dyn Sig` 承载外部世界端口 | 100% 纯 PMR：`Vec(T)` / `ThinVec(T)` / `HashMapU64(V)` 不随分配器或策略分裂类型 |
| **编译期策略与裁剪** | `?{}` | 用带关联 `EffectRow` 和编译期常量的 `Policy` 在单态化期做零开销折叠与 DCE | 热路径禁止逐元素虚调用，极端微基准允许同 `sig` 写 `?{ S: Sig }` 退回静态单态化 |
| **静态控制流通道** | `!{}` | 由 `Policy::Effects` 派生 | 默认路径（`TrapOom`、`Unstoppable`、`InfoLevel`）折叠为 `!{}`；按需展开为三通道（Value / Error / Stopped）或 `Blocking` |

---

## 2. 已完成基线回顾（Phase A & Phase B）

| 阶段 | 提交 | 已落地内容 |
|---|---|---|
| **Phase A（Stage 2.0）** | `1359bb0` | `witness.lain` 新增 `ty_expr_mentions_self`（拦截非首参/返回值 `Self`）与 `fe.contexts.len != 0` 拒绝；新增 `tests/fail/21..24` 与 `tests/staged_context.lain` 并注册至 `runner.lain`。 |
| **Phase B（Stage 2.1）** | `942c53c` | `std/mem.lain` 引入 `RawAllocSig`（16B）、`OomPolicy`、`TrapOom`、`FallibleOom`、`alloc_with`/`free_with` 与 Staged `allocator`/`temp_allocator`；`ThinVecHdr` 瘦身至 32B、`Vec` 瘦身至 48B；`HashMapU64`/`Sds`/`ArcSlice` 及 `std/`、`src/` 同步迁移；`src/backend/x64.lain` 清理全部 25 处 `!{ OomErr }`。 |
| **Phase B 验收（Stage 2.2）** | `2803c33` | 新增 `tests/staged_mem.lain`（布局断言 16B/32B/48B、纯 PMR 跨分配器测试、`TrapOom` vs `FallibleOom` 双策略测试）；全量 `runner.lain` 45/45 通过；刷新 `bootstrap/lainc.lir`。 |

---

## 3. 全仓摸底快照（基于 `2803c33`）

### 3.1 轻量环境模块现状
- **`std/time.lain`（2,670 B）**：
  - 现有静态 `Clock` sig（仅 `now_ns`）、`Monotonic` / `ZeroClock` 与三端 `os_nanos()`（含 `comptime if is_vm()` 走 `lain_vm_nanos`）。
  - 全仓仅 5 处引用：`std/async/coro.lain`、`std/diag/bench.lain`、`std/diag/trace.lain`、`std/lib_std.lain`、`tools/wired/lib/pkg.lain`，且仅调用 `monotonic_ns/us/ms`。
- **`std/log.lain`（2,232 B）**：
  - 现有手写 tagged union `LoggerHandle`（`Plain` / `WithCtx`）+ `pub context logger: LoggerHandle::Self = LoggerHandle::stdout()`，级别为 `LogLevel = enum { Info, Pass, Fail, Warn }`。
  - 全仓仅 5 个文件引用：`std/build.lain`、`std/build/cc.lain`、`examples/http_server/{build,main,server}.lain`，均只用 `log::{info, pass, fail, warn}` 与 `@{ logger }`。
- **`std/rng.lain`**：尚未创建，零历史包袱。

### 3.2 I/O 模块与残余 `OomErr` 分布
- **`std/fs.lain`（12,752 B）**：直连 `fopen/fseek/ftell`（`is_vm()` 走 `lain_vm_*`）与 Windows/POSIX 原生句柄；全仓 20 处引用。`read_all_handle` / `read_all_file` 仍残留 `!{ OomErr }`。
- **`std/net/`**：已有 `proactor.lain`（`NetErr`、`IoKind`、`IoOp`、`Completion`、`Proactor`）与 `tcp.lain`（`TcpListener`、`TcpStream`、`AcceptWorker`），`examples/http_server` 依赖之。
- **残余 `OomErr` 统计**：`std/` + `src/` 共 **823 处**（`src/` 约 769 处；`std/` 约 54 处，其中 `std/build/` 30 处、`std/json.lain` 13 处、`std/os.lain` 5 处、`std/fs.lain` 3 处、`std/bytes.lain` 3 处）。Phase C.2 先清干净 `std/fs`、`std/bytes`、`std/os`、`std/net`，`src/` 内部不阻塞主线。

### 3.3 编译器 Context 降级与 ABI 现状
- **属性解析**：`src/frontend/ast/parser.lain:149` 已有 `parse_attrs`（解析 `#[...]`，当前支持 `noalias` 等位标志）；`parse_context_decl` 在 `parser.lain:883`。
- **Sema 与类型系统**：
  - `src/frontend/sema/ctx.lain:87`：`ContextDefInfo` 记录 `val_global`、`init_global`、`staged_wits`、`staged_effs`。
  - `src/frontend/sema/types.lain:2284`：每个 `context` 当前固定生成 `_tls_ctx_v` 和 `_tls_ctx_i` 两个 `HirGlobal`。
  - `src/frontend/sema/ctx.lain:123` 与 `type_ops.lain:132,201`：`FnPtrInfo` **已内置 `fn_ptr_ctxs` 与 `ctx_explicit`**，对实现 `Fn(...)` 上下文边界检查极其有利。
- **HIR 与 Lowering**：
  - `src/frontend/sema/hir.lain:151`：`HirContextRead`、`HirContextBind`、`HirContextBlock`；`HirFn` 在 `hir.lain:217`。
  - `src/frontend/lower/emit.lain:601,619`：`lower_context_read` / `lower_context_block` 读写全局槽位。
- **后端 TLS**：`src/backend/c99.lain:230` 对 `_eff_state` 与 `_tls_*` 生成 `static _Thread_local uint8_t d_...`。
- **关键结论**：如果在 **Sema/HIR 阶段**将 `#[ctx(param)]` 上下文按 `cidx` 升序展开为隐藏末尾参数，则 **C99 / x64 / LLVM 三个后端零改动即可自动获得寄存器传递与多线程安全**。

### 3.4 `std/async/execution.lain` 现状与编译器强依赖
- 现有 `std/async/execution.lain`（16,802 B）提供 `Scheduler`、`Sender(T)`、`InlineScheduler`、`PoolScheduler`、`Just`、`Then`、`On`、`sync_wait`、`bulk`、`Pair`、`ThenEnv`、`UponError`、`WhenAll2`。
- **编译器自身多核并行强依赖（7 个调用点）**：
  - `src/backend/c99.lain`（`PoolScheduler` + `bulk`）
  - `src/frontend/lower/emit.lain`（`Scheduler`、`InlineScheduler`、`PoolScheduler` + `bulk`）
  - `src/kernel/ir/opt.lain`（`Scheduler`、`InlineScheduler`、`PoolScheduler` + `bulk`）
  - `src/kernel/ir/opt/reach.lain`（`PoolScheduler` + `bulk`）
  - `src/kernel/ir/verify.lain`（`PoolScheduler` + `bulk`）
  - `src/driver/pipeline.lain`（import）
  - `std/process.lain`（`sync_wait`）
- **兼容性要求**：Phase D 重构时必须保留旧 API 兼容层或同步迁移上述 7 处调用点，绝不破坏编译器自举与多核加速。

---

## 4. 关键工程决策与顺序调整

相较原始顺序（C → D → E），落地前确认 **5 条硬性工程修正**：

1. **将 Phase E.1（核心 `#[ctx(param)]`）前置到 Phase D 之前**：
   - Phase D 的 `when_all2` / `with_task_group` / `on_cpu` 会在 worker 线程执行用户闭包。
   - 若此时 `allocator` / `clock` / `rng` / `exec` 仍走 TLS 槽位，worker 线程读到的是默认全局 TLS，会导致多线程与 DST 串线；先做 E.1 可避免在 Phase D 手写随后又要推倒的跨线程 TLS 搬运代码。
2. **`std/log` 的零求值 DCE 必须由惰性闭包或宏保障**：
   - Lain 函数调用为严格求值（eager），仅靠函数内 `comptime if Policy::min_level` 无法阻止调用点参数（如 `f"..."` 格式化）先求值。
   - 约定：提供惰性闭包入口（如 `log::debug_lazy(tag, || ...)`）或编译期宏，同时在普通 `log::debug` 内做 `comptime if` 裁剪，确保 Release 下零格式化开销。
3. **`std/fs` 与 `std/net` 分层演进，不强行套同一个 `IoStep`**：
   - `RawNetSig` 直接对接 `std/net/proactor.lain` 走 `IoStep` + `SyncIo / AsyncIo`。
   - `RawFsSig` 优先打通 `OsFs`（保留 `is_vm()` 三端 parity）与 `MemFs` 沙箱接口，不强行把同步文件读写包装成 `Pending(token)` 状态机。
4. **`when_all2` 的线性资源零泄露必须使用 `Uninit(T)` + 原子内存序**：
   - 配合 Phase B 新增的 `ImplicitReloc` 与 `OverwriteLinear` 检查，栈上 `Frame` 的 `va`/`vb` 槽位必须采用 `Uninit(TA)` / `Uninit(TB)` + `init_at` / `drop_at`。
   - `has_va` / `has_vb` 状态位用 `AtomicU64` 的 `Release` / `Acquire` 保护，防止主线程在 Error/Stopped 清理时读到半写入槽位。
5. **带 `#[ctx(param)]` 的函数不可隐式退化为裸 `Fn(...)`**：
   - 隐藏末尾参数改变了底层调用约定，必须在 `type_ops.lain` 的 `fn_ptr_compat` / `fn_matches_ptr` 中禁止隐式剥离 `param` 上下文，并配负向单测锁死。

---

## 5. 调整后的分阶段实施路线

推荐执行顺序：**Phase C.1 → Phase C.2 → Phase E.1 → Phase D → Phase E.2**。每个阶段独立验证并做原子提交。

### Phase C.1：轻量环境能力闭环（`std/time`、`std/log`、`std/rng`）
- **`std/time.lain`**：
  - 定义纯 `!{}` 对象安全 `ClockSig`：`Self`、`now_ns(Ref(Self)) -> u64`、`sleep_ms(Mut(Self), u64) -> ()`。
  - 定义 `WaitPolicy`（`SyncWait`：`Effects = !{}`；`AsyncWait`：`Effects = !{ Blocking }`，供后续协程/执行器对接）。
  - 实现 `OsClock: ClockSig`（保留 `is_vm()` / Windows / POSIX 分支）与 `FakeClock: ClockSig`（含 `advance_ms(Mut(Self), u64)`、`set_ns(Mut(Self), u64)`，零真实等待）。
  - 声明 `pub context clock: dyn ClockSig = os_clock() ?{ wait: WaitPolicy = SyncWait } !{ wait::Effects };`。
  - 保留既有 `monotonic_ns/us/ms` 与 `Clock` 静态 sig 兼容。
- **`std/log.lain`**：
  - 扩展 `LogLevel` 支持 `Trace`、`Debug`、`Info`、`Pass`、`Warn`、`Fail`（提供 `level_rank(LogLevel) -> u8`）。
  - 定义纯 `!{}` 对象安全 `LogSinkSig`：`Self`、`emit(Mut(Self), LogLevel, StringView::Self, StringView::Self) -> ()`。
  - 实现 `StdoutSink: LogSinkSig` 与 `MemLogSink: LogSinkSig`（记录条数与最近内容，供单测与 DST 断言）。
  - 定义 `LogPolicy`（编译期 `min_level: u8`）与内置 `TraceLevel`、`DebugLevel`、`InfoLevel`、`WarnLevel`。
  - 升级 `pub context logger: dyn LogSinkSig = stdout_sink() ?{ log_pol: LogPolicy = InfoLevel } !{};`。
  - 新增 `log::with_field` 作用域字段挂载（或栈上前缀包装 sink）及 `log::debug` / `log::debug_lazy`（`comptime if log_pol::min_level > ...` 零求值 DCE）。
  - 保留 `log::info/pass/fail/warn` 原有签名兼容。
- **`std/rng.lain`（新建）**：
  - 定义纯 `!{}` 对象安全 `RngSig`：`Self`、`fill_bytes(Mut(Self), MutSlice(u8)) -> ()`（强制批量接口避免热循环虚调用）。
  - 实现 `SplitMix64` / `Xoroshiro128` 确定性伪随机引擎（支持 `from_seed(u64)`、`next_u64`、`fill_bytes`）。
  - 定义 `RngPolicy` 与 `pub context rng: dyn RngSig`。
  - 提供便捷封装 `rng::fill_bytes(MutSlice(u8)) @{ rng }`、`rng::next_u64() @{ rng } -> u64`。
  - 在 `std/lib_std.lain` 注册 `std::rng`（以及 `std::log`）。
- **验证与门禁**：
  - 新增 `tests/staged_env.lain` 并注册至 `tests/runner.lain`（默认 + `--opt`）：验证 `FakeClock` 毫秒推进、`MemLogSink` 捕获与 `InfoLevel` 下 `debug_lazy` 回调零调用、`SplitMix64` 固定种子确定性复现。
  - 跑通全量 `tests/runner.lain`。

### Phase C.2：I/O 抽象与 `std/` 残余 `OomErr` 清理
- **`std/fs.lain`**：
  - 定义纯 `!{}` 对象安全 `RawFsSig`（文件存在检查、读取至 `Mut(Vec(u8))` / 缓冲区、写入、删除）。
  - 实现 `OsFs: RawFsSig`（复用现有 `is_vm()` / Windows / POSIX 实现）与 `MemFs: RawFsSig`（纯内存路径->字节映射，供 DST 使用，走 `@{ allocator }`）。
  - 声明 `pub context fs: dyn RawFsSig`。
  - 清理 `read_all_handle`、`read_all_file` 残留的 `!{ OomErr }`。
- **`std/net/proactor.lain`、`std/net/tcp.lain`、`std/net.lain`**：
  - 定义非阻塞友好状态 `IoStep = enum { Ready(u64), Pending(u64), Err(i64) }`。
  - 定义纯 `!{}` 的 `RawNetSig` 与 `IoPolicy`（`SyncIo` / `AsyncIo`），对接现有 `Proactor`。
  - 声明 `pub context net: dyn RawNetSig`，保持 `examples/http_server` 正常编译通过。
- **`std/bytes.lain`、`std/os.lain`**：
  - 清理两文件残留的 8 处 `!{ OomErr }`，与 Stage 2 默认 `TrapOom` 零效果契约对齐。
- **验证与门禁**：
  - 新增 `MemFs` 读写删沙箱测试与 `IoStep` 单元测试；跑通全量 `tests/runner.lain` 与 `examples/http_server` 编译检查。

### Phase E.1：核心 `#[ctx(param)]` 隐藏参数 ABI（前置）
- **AST 与 Parser**（`src/frontend/ast/model.lain`、`parser.lain`）：
  - 扩展 `parse_attrs` 支持 `#[ctx(param)]` 与 `#[ctx(tls)]`；在 `ContextDecl` 增加 `abi_mode: u8`（`0 = tls`, `1 = param`）。
  - 首批标注策略：
    - `#[ctx(param)]`：`allocator`、`temp_allocator`、`clock`、`rng`（及后续 `exec`）。
    - `#[ctx(tls)]`：`logger`、`fs`、`net`（及后续 `io_exec`、`cpu_exec`、`stdio`、`current_src_path` 等）。
- **Sema & HIR**（`src/frontend/sema/{ctx,types,hir,checker,consts,type_ops}.lain`）：
  - `ContextDefInfo` 记录 `abi_mode`；`param` 模式不分配 `_tls_ctx_v`/`_tls_ctx_i` 全局段。
  - `HirFn` 记录有序的 `param_ctxs`（按 `cidx` 升序排列）；Sema 为声明了 `param` 上下文的函数在末尾自动追加对应隐藏参数 `HirParam` / `HirLocal`。
  - 调用点自动追加对应实参：优先取当前 `ContextBlock` 局部绑定值，其次透传外层函数的隐藏参数，最次求值该 context 的 `default_expr`。
  - `type_ops.lain` 中 `fn_ptr_compat` / `fn_matches_ptr` 严禁带 `param` 上下文的函数隐式转为无该上下文的 `Fn(...)`。
- **Lowering**（`src/frontend/lower/emit.lain`）：
  - `HirContextRead` 对 `param` 模式直接读取对应隐藏参数/局部绑定，零 TLS 读写。
  - `HirContextBlock` 对 `param` 模式仅绑定局部值，零 TLS save/restore。
- **验证与门禁**：
  - 新增负向测试 `tests/fail/25_ctx_param_fnptr.lain`（带 `#[ctx(param)]` 的函数不可赋给裸 `Fn(...)`）。
  - 新增正向测试 `tests/ctx_param_abi.lain`：验证生成 C99 中无 `_tls_` 读写、嵌套 `@{ ... }` 恢复正确、多线程并发覆写不串线。
  - 跑通全量 `tests/runner.lain` 与 `stage2.c == stage3.c` 自举不动点。

### Phase D：`std/async/execution.lain` 三通道并发 + 全栈 DST
- **基础载体与执行域**：
  - 定义 `Stopped = effect { op stopped() -> Never; };`。
  - 定义纯 `!{}` 对象安全 `ExecSig`：`Self`、`spawn(Mut(Self), Mut(u8), Fn((Mut(u8)) -> ())) -> bool`、`is_stopped(Ref(Self)) -> bool`。
  - 定义 `StopPolicy`：`Unstoppable`（`Effects = !{}`，`check_stop` 空操作零开销折叠）与 `Cancellable`（`Effects = !{ Stopped }`，`check_stop` 轮询 `exec.is_stopped()` 并触发 `perform Stopped.stopped()`）。
  - 声明三个一等执行域上下文：
    - `#[ctx(param)] pub context exec: dyn ExecSig ... ?{ stop: StopPolicy = Unstoppable } !{ stop::Effects }`
    - `#[ctx(tls)] pub context io_exec: dyn ExecSig ...`
    - `#[ctx(tls)] pub context cpu_exec: dyn ExecSig ...`
  - 实现 `on_cpu` / `on_io`：栈上构造 `RoutedExec { target: dyn ExecSig, cancel_src: dyn ExecSig }`，切换调度目标同时保留外层取消链。
- **直写结构化并发原语**：
  - **`when_all2`**：栈上 `Frame`（`Uninit(TA)`、`Uninit(TB)`、`AtomicU64` 的 `has_va`/`has_vb`/`state`、`ChildExec` 含局部 `stop_flag`）；worker 入口用 `handle` 捕获 `Error` / `Stopped` 并通过 CAS 抢占首个异常状态、立即置位 `stop_flag` 广播取消；主线程退出前先 join 全部子任务，若处于 Error/Stopped 路径则用 `Acquire` 检查 `has_va`/`has_vb` 并对已初始化的线性值执行 `drop_at`。
  - **`bulk`**：保留并升级为复用 `exec` 与 `ChildExec`（同时兼容编译器 7 处现有调用点或一并迁移）。
  - **`with_task_group`**：动态扇出，任务槽位走当前 `@{ allocator }`（支持外层局部 Arena），复用同一套 `ChildExec` 与三通道语义，退出作用域前强制 join。
  - **`with_timeout(ms, body)`**：对接 `@{ clock }` + `ChildExec`，超时置位触发 `Stopped`。
  - **`DeterministicExec`**：单线程可重放队列调度器（支持可控步进与确定性调度顺序，供 DST 使用）。
- **验证与门禁**：
  - 新增 `tests/staged_dst.lain` 并注册至 `tests/runner.lain`：
    - **三通道线性资源安全单测**：`when_all2` 中 A 产出线性资源（带析构计数）、B 报错或超时，验证 A 的资源被准确 drop 且主线程收到对应 Error / Stopped。
    - **全栈确定性仿真测试（DST）**：同时通过 `with context` 注入 `LeakCheckAlloc`、`DeterministicExec`、`FakeClock`、`MemFs`、`MemLogSink`、`SplitMix64`，零真实磁盘、零真实 sleep、零内存泄露完成并发与超时仿真。
  - 跑通全量 `tests/runner.lain`、`stage2.c == stage3.c` 自举不动点，并刷新 `bootstrap/lainc.lir`。

### Phase E.2：跨 ABI 桥接收口与最终自举
- **跨 ABI 自动桥接**（`src/frontend/sema/`、`src/frontend/lower/emit.lain`、`src/backend/c99.lain`）：
  - Lain 函数传给 `extern "C"` 裸回调时，编译器自动在调用点同步所需 `param` context 到过渡 TLS 槽并生成纯 C ABI trampoline。
  - `#[export]` 导出函数入口自动从 TLS 装填所需 `#[ctx(param)]` 参数。
- **最终验收**：
  - 跑通全量 `tests/runner.lain`（含全部负向测试、正向测试、DST、三端 parity 与示例）。
  - 校验生成 C99/LIR 在默认 `TrapOom` / `Unstoppable` / `InfoLevel` 下无多余 `OomErr` 分支、`is_stopped` 轮询或 `debug` 格式化调用。
  - 完成 `stage2.c == stage3.c` 字节级不动点并刷新 `bootstrap/lainc.lir`。

---

## 6. 多线程安全契约与关键风险控制

- **结构化生命周期**：`when_all2` / `with_task_group` / `on_cpu` / `on_io` 强制在退出作用域前 join 所有子任务，确保栈上 Arena、`ChildExec`、`Frame` 永不悬空；detached spawn 禁止捕获栈上局部 context。
- **线程安全分配器**：并发子任务边界不得盲目共享单线程无锁 `Arena` / `BumpArena`；跨线程共享需使用线程安全分配器包装或各自池分配器。
- **线性资源零泄露**：并发合流结构一律使用 `Uninit(T)` + `init_at`/`drop_at` + `AtomicU64`（Release/Acquire）精确追踪初始化状态。
- **三端 Parity 保障**：`std/time`、`std/fs`、`std/log` 等标准库改动必须保留 `comptime if is_vm()` 分支，防止破坏 Lain-VM / C99 / Native x64 三端一致性。

---

## 7. 进度跟踪

- [x] **Phase A（Stage 2.0）**：前端对象安全边界加固 + `tests/fail/21..24` + `tests/staged_context.lain`（`1359bb0`）
- [x] **Phase B（Stage 2.1 + 2.2）**：`std/mem` + `thin_vec`/`vec`/`map` + `x64.lain` 去 `OomErr` + `tests/staged_mem.lain` + `bootstrap/lainc.lir`（`942c53c`, `2803c33`）
- [x] **Phase C.1**：`std/time`（`ClockSig`/`FakeClock`）+ `std/log`（`LogSinkSig`/DCE）+ `std/rng`（`RngSig`）+ `tests/staged_env.lain`（另修 `witness.lain` `Path` 首段 `Self` 误判与 `emit.lain` `call_indirect` sret 支持，`runner` 47/47 通过）
- [x] **Phase C.2**：`std/fs`（`RawFsSig`/`OsFs`/`MemFs`）+ `std/net`（`IoStep`/`RawNetSig`/`IoPolicy`/`LoopbackNet`）+ 清理 `std/{fs,bytes,os}` 残余 `OomErr` + `tests/staged_io.lain`（`runner` 49/49 通过）
- [ ] **Phase E.1**：`#[ctx(param)]` / `#[ctx(tls)]` 隐藏参数 ABI + `Fn(...)` 边界校验 + `tests/ctx_param_abi.lain`
- [ ] **Phase D**：`std/async/execution.lain` 三通道并发原语 + 全栈 DST（`tests/staged_dst.lain`）+ 刷新 `bootstrap/lainc.lir`
- [ ] **Phase E.2**：`extern "C"` / `#[export]` 跨 ABI 自动桥接 + 最终全量回归与自举收口
