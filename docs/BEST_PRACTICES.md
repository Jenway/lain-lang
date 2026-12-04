# Lain 语言最佳实践（Best Practices）

本文总结自 `lainc` 自举编译器重构与性能优化实战，面向“既要系统级性能与可控内存，又要代码清晰优雅”的 Lain 工程实践。

---

## 1. 类型与指针安全：远离裸 `u64`，善用 `Ref`/`Mut`、`()` 与 `Never`

- **上层禁止用 `u64` 充当无类型指针或万能句柄**：
  - 优先使用带类型的 `Ref(T)`（只读借用）和 `Mut(T)`（可变借用），或用轻量 `struct` 包装索引（如 `TypeId { idx: u32 }`、`ValId { id: u64 }`），把“不可混用”的约束交给 `sema`。
  - 无返回值函数省略 `-> ...`（即 `unit` / `()`），永不返回的函数（如 `fail` / `trap` / `abort`）显式标注 `-> Never`。
- **窄整数（`i32` / `u32`）字面量注意显式类型**：
  - 需要哨兵值（如哈希表空槽）时，优先用 `u32`（`0` 表示空、`idx + 1` 表示有效下标），避免混入带符号负字面量引发宽窄位宽不一致。

---

## 2. 内存与所有权：`?{ al: Allocator }`、分阶段 `deinit` 与 `reloc`

- **容器与上下文必须配对 `deinit`**：
  - 所有内部持有 `Vec` / 堆缓冲区的模块（如 `Scope`、`DropTracker`、`FactSet`、`RawAst`、`AstModule`、`HirModule`、`IrModule`）都应提供 `deinit(s: Mut(Self))`。
  - 使用 `take()` / `swap()` 换出旧值时（如 `Scope::swap`），务必立即对返回的旧值调用 `deinit`，防止临时缓冲区静默泄漏。
- **阶段化生命周期（Phase-by-Phase Lifetime）**：
  - 在流水线（如 `driver/pipeline.lain`）中避免深层嵌套回调把所有中间产物同时挂在栈上；每进入下一阶段，立即 `deinit` 上一阶段的中间数据结构。
- **善用 `?{ al: Allocator }` 注入阶段性 Arena**：
  - 标准库 `std/mem.lain` 已提供 `ChunkArena` 与 `ArenaAlloc`；对生命周期同生共死的临时解析/中间结构，通过 `?{ al: Allocator }` 注入 Arena 并在阶段结束整块 `ChunkArena::drop`。
- **所有权转移显式写 `reloc(...)`**：
  - 返回或移交局部聚合体/容器时使用 `reloc(x)`，让移动语义一目了然，配合 `take()` 避免浅拷贝导致的双重释放（Double Free）。

---

## 3. 错误与能力边界：用 `?{}` 传能力，用 `!{}` 管控制流

- **显式能力上下文 `?{ ... }`**：
  - 将分配器（`?{ al: Allocator = SystemAlloc }`）、输出流（`?{ out: Sink }`）、调度器等环境依赖放到 `?{}` 隐式参数里，避免全局可变状态和长参数列表。
- **代数效应 `!{ ... }` + `handle` 分层**：
  - 底层逻辑只声明 `!{ OomErr, ... }` 并 `perform`，不在每层手写错误码透传；
  - 在阶段边界用 `handle ... with { return(v) => ..., oom(_) => ..., fail(e) => ... }` 集中收敛处理并保证资源清理。

---

## 4. 性能与数据结构原则

- **热点查表严禁在 `Vec` 上 O(N) 线性遍历**：
  - 符号表（`Scope`）、类型驻留（`intern` / `intern_fn_ptr`）、泛型实例化缓存（`InstIndex`）、切片类型缓存（`slice_cache`）等高频路径，必须使用开放链式哈希索引（`buckets: Vec(u32)` + `next: Vec(u32)` + `hashes: Vec(u64)`）或按 `id` 直接索引，保持均摊 O(1)。
- **避免热路径重复分配临时 `Vec`**：
  - 高频辅助函数优先复用调用方 `Ctx` 上的 scratch buffer（记录 `base = buf.len()`，退出时 `buf.truncate(base)`），或将临时 `Vec` 及时 `deinit`。
- **C99 后端优化配合**：
  - 保持 IR 优化（`promote_multi_write_scalar_allocas` 支持 `Lea(base, 0)` 别名、`dce_proc` 消除死 `Alloca`），避免大量未提升的栈数组与冗余 `lain_load`/`lain_store` 拖慢下游 C 编译器。

---

## 5. 代码组织与优雅度

- **消除重复流水线**：同构的多阶段流程（如 `run_vm` 与 `emit_c99_with_opts`）抽取单一共享主干（`compile_to_ir`），通过返回值或 Sink 区分末端行为。
- **模块内聚、对外最小接口**：用 `module { ... pub { ... }; }` 隐藏内部辅助函数（如 `hash_name`、`rehash`），对外只暴露稳定的 `Self` 与操作原语。
- **写小而单一职责的函数**：长函数拆分成清晰的阶段子函数，早返回（early return）减少嵌套层级。
