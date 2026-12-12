# Lain-Lang 编译器与标准库落地计划（v3 主线）

## 0. 全局设计铁律（本地 Agent 执行必读，严禁偏离）

在修改任何前端、IR 或标准库代码前，必须严格遵守以下已定稿契约：

1. **无 Borrow Checker**
* `Ref(T)` / `Mut(T)` 是类型化、非空、自然对齐的只读/可变指针，**禁止实现 Rust 式的排他借用检查、路径冲突分析、生命周期 `'a` 或逃逸分析**。
* 降级到 LAINIR 时，`Ref(T)` 默认下发 `ReadOnly + NonNull + Align`，`Mut(T)` 默认下发 `NonNull + Align`——**默认禁止对 `Mut(T)` 下发 `NoAlias**`（否则无 borrow checker 下存在同址双 `Mut` 时会导致误优化）。
* `NoAlias` 仅在参数显式标注 `#[noalias]` 时下发，或由 `std::algo` 等库契约保证。
* 动态内存防悬空依赖 Arena/池的 64 位 Generation ID 确定性 Trap，不靠静态借用检查。


2. **Value Type 4 项静态能力（无需 `copy`/`linear`/`pin` 关键字）**
* `TY_COPY`（自动推导）：标量、`Ref`/`Mut`/`Slice`，或全部字段为 `Copy` 且无自定义 `drop` 的聚合类型。
* `TY_RELOC`（默认开启）：所有类型默认支持按位破坏性移动；仅标注 `#[no_reloc]` 或含 `!Reloc` 字段（如自引用协程帧）时清 0，禁止 `reloc`。
* `TY_ZEROABLE`（静态校验）：仅全 0 位模式合法的类型（数值、`bool`、`Option(Ref/Mut)` 及全字段 `Zeroable` 聚合）；`Ref`/`Mut`/`Slice` 清 0。
* `TY_LINEAR`（自动涌现）：存在 `T.drop` 且 `T.DropEffects != !{}` 时自动升级为 Linear，禁止静默丢弃。


3. **值类别与显式所有权公理**
* 仅 `Place`（左值）、`Value`（`prvalue` 就地构造配方）、`Uninit(T)`（未初始化槽位）三态，无 `xvalue`。


* **全场景显式 `reloc`（零例外）**：所有 `!Copy` 左值移交所有权（赋值、传参、构造、UFCS、`return reloc(x);`）一律显式写 `reloc(x)`。
* **匿名临时值寿命**：一律在当前完整语句的分号 `;` 处销毁，禁止隐式生命周期延长，禁止将临时值的 `Ref`/`Mut` 绑定到局部变量。
* **统一 `drop` 签名**：无论 Affine 还是 Linear，统一按值消费 `pub let drop = func(self: Self) !{ ... } -> ()`；废弃旧 `auto_drop` 布尔开关。
* **`unpack(reloc(self))`**：拆解结构体字段并跳过外层 `drop`；若类型有自定义 `drop` 或私有字段，仅限定义该类型的 `module` 内部可调用。


4. **自举约束**
* 任何涉及 `src/` 的阶段完成后，必须验证 `build\build_runner.exe --bootstrap` 通过且 `stage2.c == stage3.c` 不动点成立。
* 严禁擅自修改测试用例断言来“凑通过”。



---

## Phase 0：恢复回归门禁与高危止血（前置阻断）

**目标**：让 14 个测试套件全部可加载、可编译、可运行并接入构建脚本；同时立刻拆掉 `Mut` 默认 `NoAlias` 的错误优化隐患。

### 任务 0.1：撤销 `Mut` 默认 `NoAlias` 并补齐 `NonNull` / `Align`

* **涉及文件**：`src/frontend/lower/emit.lain:649-651`、`src/kernel/ir/model.lain:90-99`。
* **改动**：
* 将 `Mut` 参数的默认 `MemAxiom` 从 `NoAlias` 改为 `NonNull` + `Align(align_of(T))`。
* 将 `Ref` 参数的默认 `MemAxiom` 改为 `ReadOnly` + `NonNull` + `Align(align_of(T))`。
* 保持 `Bool` 的 `Range{0, 1}` 不变。



### 任务 0.2：修复失效 `import` 路径，恢复 `test.lain` 加载

* **涉及文件**：`tests/ir_verify_test.lain:3-13`、`examples/lib/self_hosted_pipeline_support.lain:1-13`。
* **改动**：
* 将已删除的旧模块路径（`src::ir::*`、`src::host::*`、`src::vm::*`、`src::meta::*`）迁移到当前真实模块路径（`src::kernel::ir::*`、`src::kernel::vm::*`、`src::backend::c99` 等），恢复 `test.lain` 可正常加载。



### 任务 0.3：逐个修复 4 个现存套件编译失败

1. **`tests/lang/core.lain:156:39`**（`StructLitNotStruct`）
* 定位 `src/frontend/sema/checker.lain` 对模块限定枚举变体（`LangExport.KindAlias.Beta`）的解析路径，区分无载荷枚举变体与结构体字面量。


2. **`tests/lang/effects.lain:157:3`**（`UnhandledEffect`）
* 排查 `checker.lain` 中 `perform Raise.fail(v)` 所在函数的效应行收集与 `handle` 作用域匹配逻辑。


3. **`tests/lang/value_raii.lain:139-140`**（`init_at` 返回类型推导失败 + `DropAt` 未析构）
* 在 `src/frontend/sema/checker.lain:1249-1254` 修复 `init_at(u, val)` 返回 `Mut(T)` 的类型推导（由 `Uninit(T)` 或 `val` 推导出 `T`）。
* 在 `src/frontend/lower/emit.lain:300` 修复 `DropAt(dr)`：不再仅求值地址，改为按 `dr` 指向类型 `T` 查找并调用 `T.drop`。


4. **`tests/std/sync_thread_meta.lain:83:25`**（`macro(...)` 解析失败）
* 核查 `src/driver/macros.lain`（739 行死代码）与 `src/driver/cli.lain:105-113` 的 `t42` 宏用例路径，在 `src/frontend/ast/parser.lain` 与 `src/driver/pipeline.lain` 恢复 `macro(...)` 声明的解析与展开链路（确保不再触发 >120s 超时）。



### 任务 0.4：排查合并编译性能瓶颈并接入构建回归

* **涉及文件**：`tools/build/next_v3.lain`、`src/frontend/sema/checker.lain`、`src/frontend/lower/emit.lain`。
* **改动**：
* 定位合并编译 13 个套件耗时 >10 分钟的根因（重点排查 `checker.lain` 泛型单态化去重缓存与 `emit.lain` 线性扫描），解决 O(N²) 退化。
* 在 `tools/build/next_v3.lain` 增加测试回归步骤（逐套件或全量 `test.lain` + `lainc_stage2 --test`），并确保失败时返回非零退出码。



### Phase 0 验收标准

* `build\build_runner.exe --bootstrap` 返回 0，且 `stage2.c == stage3.c`。
* `build\lainc_stage2.exe --test` 返回 0。
* `test.lain` 全部 14 个套件通过编译与运行（14/14 PASS），合并编译耗时回归到秒级。

---

## Phase 1：Value Type 与纯指针/切片语义完整落地

**目标**：把第 0 节定稿的 Value Type 规范完整落进 `src/frontend/sema/` 和 `src/frontend/lower/`，彻底替换当前 41 行的简化 `DropTracker` 和临时 `auto_drop` 开关。

### 任务 1.1：`HirType` 4 位静态能力属性与统一 `drop` 登记

* **涉及文件**：`src/frontend/sema/hir.lain:59-72`、`src/frontend/sema/checker.lain:702-733`、`src/frontend/ast/parser.lain`。
* **改动**：
* 在类型元数据中新增 4 个标志位：`TY_COPY`、`TY_RELOC`、`TY_ZEROABLE`、`TY_LINEAR`。
* 实现属性自动推导：
* `TY_COPY`：标量、`Ref`/`Mut`/`Slice`，或全字段 `TY_COPY` 且无 `drop` 的结构体/枚举/数组；
* `TY_RELOC`：默认置 1；解析并支持 `#[no_reloc]` 属性，或含 `!TY_RELOC` 字段时清 0；
* `TY_ZEROABLE`：整数、浮点、`bool`、`Option(Ref/Mut)` 及全字段 `TY_ZEROABLE` 聚合；`Ref`/`Mut`/`Slice` 强制清 0；
* `TY_LINEAR`：存在 `T.drop` 且其效应行非空（`DropEffects != !{}`）时置 1。


* 废弃 `auto_drop` 显式真值开关：只要模块/类型定义了 `drop(self: Self) !{...} -> ()`，自动登记到 `HirModule.drop_fns`（迁移期间若现有测试仍用旧签名，同步更新 `tests/lang/value_raii.lain` 与 `src/` 内部调用点）。



### 任务 1.2：`Uninit(T)` 正式类型化与生命周期原语闭环

* **涉及文件**：`src/frontend/sema/hir.lain`、`src/frontend/sema/checker.lain:1149,1231-1272`、`src/frontend/lower/emit.lain`。
* **改动**：
* 在 `HirType` 中为 `Uninit(TypeId)` 建立正式变体（替换 `checker.lain:1149` 的字符串白名单），禁止对 `Uninit(T)` 直接 `deref` 读值。
* `init_at(slot: Uninit(T), val: Value(T)) -> Mut(T)`：消费 `slot`，`prvalue` 走 `sret` 直接构造进目标地址。
* `init_zero(slot: Uninit(T)) -> Mut(T)`：强制校验 `T` 具备 `TY_ZEROABLE`，否则 `sema` 报错。
* `drop_at(ptr: Mut(T)) -> Uninit(T)`：调用 `T.drop`（若 `TY_LINEAR` 则在效应检查中强制要求 `!` 传播或处理），返回原地址作为 `Uninit(T)`。
* 新增 `unpack(val: Value(S))` 原语：返回结构体字段元组并跳过 `S.drop`；若 `S` 定义了自定义 `drop` 或存在非 `pub` 字段，仅限定义 `S` 的模块内部调用，外部调用直接 `sema` 报错。



### 任务 1.3：`sema` 级 `!Copy` 槽位 CFG 状态机（替换简化 `DropTracker`）

* **涉及文件**：`src/frontend/sema/checker.lain`、`src/frontend/lower/drop.lain`、`src/frontend/lower/emit.lain:332,501-563`。
* **改动**：
* 将存活追踪前移到 `sema`，为每个 `!TY_COPY` 局部 `Place` 维护 `Live` / `Moved` 状态：
* **全场景显式 `reloc**`：任何 `!TY_COPY` 局部 Place 传给按值参数、赋值给 `let`、构造结构体、UFCS 消费方法、或 `return reloc(x);`，未写 `reloc` 一律报错；`reloc(x)` 要求 `TY_RELOC` 且当前为 `Live`，执行后置 `Moved`。
* **重新赋值 `x = val;**`：
* `x` 为 `Moved` $\to$ 写入新值，槽位复活为 `Live`；
* `x` 为 `Live` 且 `!TY_LINEAR` $\to$ 先插入旧值 `T.drop`，再就地构造新值；
* `x` 为 `Live` 且 `TY_LINEAR` $\to$ 编译报错（禁止隐式覆盖丢弃）。


* **分支汇合（`if` / `match`）**：
* `TY_LINEAR`：各分支结束状态不一致直接报错；
* `!TY_LINEAR`：状态不一致时生成 1-bit `drop_flag` 供退出作用域决定是否 `drop`。


* **循环回边**：禁止在未重新赋值的情况下跨迭代重复消费外层 `Place`。
* **退出边（`}` / `return` / `break` / `!` 中止）**：`Live` 的 `!TY_LINEAR` 按声明逆序插入 `T.drop`；`Live` 的 `TY_LINEAR` 必须已 `Moved`（或在 `!` 中止边绑定了合法的 `on_abort` 同步清理块），否则报错。
* **匿名临时值**：取 `ref_of`/`mut_of` 产生的匿名栈槽一律在当前完整语句分号 `;` 处销毁；禁止将其 `Ref`/`Mut` 赋给局部变量。





### 任务 1.4：指针/切片布局规范化与 `#[noalias]` 显式属性

* **涉及文件**：`src/frontend/sema/checker.lain`、`src/frontend/lower/emit.lain`、`std/option.lain`。
* **改动**：
* 支持函数参数上的 `#[noalias]` 标注，透传给 LAINIR `MemAxiom::NoAlias`。
* 在布局层为 `Option(Ref(T))` / `Option(Mut(T))` 落实 8 字节空指针优化（`None == 0`，`Some == ptr`），使其具备 `TY_ZEROABLE`。
* 确保空 `Slice(T)` / `MutSlice(T)`（`len == 0`）的 `ptr` 使用 `align_of(T)` 哨兵非空对齐地址，不破坏 `NonNull`。



### Phase 1 验收标准

* 新增并跑通以下测试（放进 `tests/lang/value_raii.lain` 或独立子套件）：
* `TY_COPY` 自动推导与 `!Copy` 全场景显式 `reloc`（含 `return reloc(x);`、错误负测）；
* `#[no_reloc]` 禁止 `reloc` 但允许 `init_at` 就地构造；
* `init_zero` 对含 `Ref(T)` 结构体编译报错、对 `Option(Ref(T))` 编译通过；
* `TY_LINEAR`（`DropEffects != !{}`）分支不一致/早退漏消费/覆盖活变量均触发编译报错，显式消费与 `unpack` 通过；
* `Moved` 槽位在循环内重新赋值复活正常析构。


* 自举不动点 `stage2.c == stage3.c` 与 14/14 套件全部通过。

---

## Phase 2：IR / 后端语义补齐、元数据通道与 Core Coroutines 完善

**目标**：补齐 LAINIR 缺失的一等 Trap 与元数据通道，收口无栈协程状态机的帧体积与线性合流。

### 任务 2.1：一等 `Trap` 指令与 `continue` 并行求值复核

* **涉及文件**：`src/kernel/ir/model.lain`、`src/kernel/ir/verify.lain`、`src/backend/c99.lain:614`、`src/backend/x64.lain`、`src/kernel/vm/engine.lain`、`src/frontend/lower/emit.lain:194-213`。
* **改动**：
* 在 `Op` 中新增 `Trap(code)` 指令；`src/backend/c99.lain` 发射独立 `lain_trap(uint64_t code)` 辅助函数打印真实错误码并 `abort()`，取代当前吞错误码的做法。


* 复核 `emit.lain:194-213` 的 `lower_continue`，确保多参数循环更新严格先求值全部实参再统一回写槽位。





### 任务 2.2：最小通用元数据通道（支撑库化特性）

* **涉及文件**：`src/kernel/ir/model.lain:104-108`、`src/frontend/ast/parser.lain`、`src/frontend/lower/emit.lain`、`src/backend/c99.lain`。
* **改动**：
* 在 `Proc` 增加不透明 `meta: Vec(IrMeta)` 字段，让前端通用装饰器（`#[noalias]`、`#[no_reloc]`、`#[loop.ivdep]`、`#[algo.multiversion]` 等）可零特判透传到中后端。
* 为全局静态数据段增加可选 `section` 标注支持，并为后续 `std::jit` / `std::test` 预留 `embed_ir` 与 `NoEliminate` 原语钩子。



### 任务 2.3：Core Coroutines（Early Split）完善

* **涉及文件**：`src/frontend/lower/emit.lain:571-593,664-675`、`src/frontend/sema/checker.lain`。
* **改动**：
* 在现有 `__coro_step` 状态机切分基础上，补齐两项帧体积控制变换：
1. **跨挂起点活性分析**：仅在两个 `perform` 之间生灭的局部变量保留在 `step` 栈帧，不写入 `Frame` 结构体；


2. **互斥阶段槽位叠加**：串行挂起点与互斥分支的跨点变量折叠进 `enum/union` 共享偏移。




* **双闭环接线**：
* 跨挂起点存在自引用指针时，自动清除 `Frame` 的 `TY_RELOC`（零 `Pin<P>`，靠 `Uninit` + `prvalue` 在 `handle` 栈帧就地构造）；


* `Frame` 的 `DropEffects` 自动推导为各挂起状态活跃变量 `DropEffects` 的并集；含 Linear 变量时 `Frame` 自动升级为 `TY_LINEAR`。







### Phase 2 验收标准

* 新增 `Trap` 回归测试验证 C99 与 VM 均报告一致的 trap code。
* 协程测试（`tests/std/coro.lain` 及新增帧大小/Linear 捕获测试）验证：非跨点临时变量不增大 `sizeof(Frame)`；挂起帧捕获 Linear 资源后放弃 `resume` 会被编译期拦截。
* 自举不动点 `stage2.c == stage3.c` 持续通过。

---

## Phase 3：标准库核心原语与高性能容器

**目标**：基于 Phase 1 的 `Uninit(T)`、`drop_at`、`TY_LINEAR` 和 Phase 2 的元数据通道，补齐系统级标准库积木。

### 任务 3.1：`std/mem.lain` 底层内存原语

* 实现 **`HeaderBuffer(Hdr, T)`**：
* 编译期计算 `BASE_ALIGN = max(align_of(Hdr), align_of(T))`、`DATA_OFFSET = align_up(size_of(Hdr), align_of(T))`；
* 运行时仅 8 字节单指针 `ptr: Mut(T)`（与裸 `T*` ABI 同构）；
* `drop` 携带 `!{ std.MustConsume }` 自动为 Linear，强制上层通过 `free_raw(cap)` 归还；
* 提供 `alloc`、`header`、`header_mut`、`uninit_slot`、`as_slice`、`as_mut_slice`、`raw_base_ptr`、`free_raw`。




* 补齐 PMR 双槽位（`allocator` / `temp_allocator`）与 64 位 Generation ID 句柄校验。

### 任务 3.2：`std/collections/` 与 `std/sync.lain` 派生容器

* 基于 `HeaderBuffer` 派生：
* `ThinVec(T)`（8 字节瘦指针数组，空容器零堆分配）；
* `Sds`（C ABI `\0` 兼容、O(1) 长度动态字符串）；
* `ArcSlice(T)`（单次分配原子引用计数切片）与 `PacketBuf(ProtoHdr)`（零拷贝协议帧）。


* 补齐 24 字节无自引用、平凡可重定位的 SSO `String` 与策略化 `Rc`/`Arc`（`?{ Counter, can_weak }`）。

### 任务 3.3：`std/algo.lain` 向量化与字符串插值

* 扩展 `std/simd.lain`（当前仅 7 个 `u8x16` 原语），增加数值向量算子（`f32x4`/`f64x2`/`i64x2` 等），在 `std/algo.lain` 提供 `algo.map` / `algo.zip_map` / `algo.reduce`（内部参数显式标 `#[noalias]` 实现纯 AOT 确定性向量化）。
* 按 `src/frontend/PLAN.md:41` 方向在 `std/` 落地安全的字符串格式化/插值（规避旧 v2 局部缓冲悬垂问题），打通 `examples/overhaul_showcase.lain`。

### Phase 3 验收标准

* `tests/std/` 覆盖 `HeaderBuffer` 四类边界测试（非对称对齐 `u8`+`u64`、零大小头部/元素、`!Copy` 就地构造中途退出、Linear 防漏编译拦截）及所有派生容器单测。


* `examples/overhaul_showcase.lain` 在当前编译器下编译通过且运行退出码为 126。



---

## Phase 4：性能工程、工具链与文档同步（中长期）

1. **自研 PGO**：LAINIR 结构化计数插桩 + `.lprof` 采样文件（带 `tree_hash` 校验）$\to$ IR 精准内联、C99 发射 `likely`/`hot`/`cold` 与函数重排。
2. **库级按需 JIT（`std::jit`）**：基于 `embed_ir` 实现 `#[jit.specialize(...)]`（运行期常量特化）与 `#[jit.profile]`（预热冻结 + W^X 降级）。
3. **VM / C99 Parity 套件与 LSP 增量缓存**：建立 VM 与 C99 后端的语义等价回归矩阵；在 `tools/lain_lsp.lain` 落地声明级红绿增量缓存。
4. **文档同步**：更新已与仓库脱节的 `src/frontend/PLAN.md`、`src/kernel/PLAN.md`、`docs/README.md` 与 `.agents/skills/lain-compiler-dev/SKILL.md`，清理 `build/` 中不再使用的历史残留文件。
