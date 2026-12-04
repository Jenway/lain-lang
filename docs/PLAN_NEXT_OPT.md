# `lainc` 编译器中长期优化与演进计划

本计划基于自编译性能剖析（基线 `4194 ms / 1606.5 MiB`，当前 `2662 ms / 361.5 MiB`）制定，覆盖架构、并行化、IR 优化、SIMD 与后端演进（第 1–7 项）；第 8 项（统一 `meta` 模型）待后续与作者共同讨论设计后推进。

---

## 第一梯队：打破 `sema`（~1.87s / 71.5%）与内存瓶颈

1. **按模块独立编译 + 增量缓存**
   - 现状：`driver/loader.lain` 将所有源码拼成单一文本，导致 `sema` 只能单核顺序执行、每次改一行都要全量重检查。
   - 目标：改为按模块产出接口摘要（`.iface`），实现并行 `parse`/`sema` 与增量缓存。
2. **Stage-2 `lower` 阶段按函数多核并行**
   - 现状：`lower` 约 `394 ms`（15.1%），`HirModule` 与 `MonoTable` 在 `lower_fn` 期间均为只读。
   - 目标：在 `comptime if is_portable_c99() == false` 下，复用 `std::thread` 将 `lower_fn` 分片并行执行。
3. **`ChunkArena` 接管 `sema` / `lower` 分配**
   - 现状：数万个小 `Vec` 各自调用 `SystemAlloc`（`calloc`/`free`），存在堆碎片与 2x 扩容余量。
   - 目标：用 `std::mem::ChunkArena` 接管阶段性临时分配，改善缓存局部性并进一步压低峰值内存。

---

## 第二梯队：IR 优化质量与 C99 产物瘦身

4. **基于 `MemAxiom`（`ReadOnly` / `NoAlias`）的 Load CSE + 完善 2 字段 SROA**
   - 利用 `Ref(T)` 的 `ReadOnly` 与 `Mut(T)` 的 `NoAlias` 消除同函数内同一字段的重复堆 `Load`；
   - 为 `promote_two_field_allocas` 补全控制流支配安全校验并正式启用，消除剩余 `[2]` 栈数组（`Slice` / `Span` / `Option`）。
5. **`c99.lain` 本地目标去 `lain_memcpy` 循环**
   - 在 `!_portable`（Windows / Linux / macOS）下用 `__builtin_memcpy` 替代手写字节循环的 `lain_memcpy`，减少 Clang `-O2` 的内联展开负担；`portable_c99` 保持纯 C99 不变。

---

## 第三梯队：语言级 SIMD 与后端演进

6. **垂直打通纯 Lain `Simd(T, N)` + 拆分 `std/bytes.lain` / `std/simd.lain`**
   - 将 `std/str.lain` 中的字节切片逻辑规范迁移到 `std/bytes.lain`（保留 `std/str.lain` 过渡重导出）；
   - 打通 `HirType::Simd` → `lower` → `LAINIR (Ty::Vec)` → `verify` / `vm` / `c99.lain`（本地 `__attribute__((vector_size))` / SSE2-AVX2，`portable_c99` 降级标量/SWAR）；
   - 用纯 Lain `Simd(u8, N)` 重写 `std/simd.lain`（`bytes_eq`、`find_byte`），加速 `reader`、`loader`、`c99_emit`。
7. **Native 后端演进**
   - **轻量自研 x64 后端**：基于 `LAINIR`（栈帧/ABI 规划 → 栈槽直通 / Linear Scan → x64 Encoder + COFF `.obj` / 内存 JIT），摆脱开发期 Clang 编译等待；
   - **C++ LLVM API 包装库**：利用 `comptime` 生成 C++ 模板实例化胶水（`ArrayRef<T>`、`SmallVector<T, N>`、`dyn_cast<T>`、`Expected<T>`），作为可选重优化与跨平台后端；
   - `portable_c99` 始终保留为零依赖自举底座。

---

## 待讨论（第 8 项）

8. **统一 `meta` 模型**：将现有的 `macro/quote`、泛型 `Module`、`comptime` 与反射统一为连贯的元编程体系。
