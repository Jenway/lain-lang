这是一份**可直接交给新 Agent 接手的完整交接计划**，已整合当前仓库真实进度、未提交改动现状、阻断缺陷与全部已定稿的语言设计契约。

---

# Lain-Lang 编译器与标准库交接计划（v3 主线）

## 一、核心设计铁律（新 Agent 必读，严禁偏离）

在修改任何前端、IR 或标准库代码前，必须遵守以下已拍板契约：

1. **无 Borrow Checker**
* `Ref(T)` / `Mut(T)` 是类型化、非空、自然对齐的只读/可变指针。**严禁实现 Rust 式排他借用检查、路径冲突分析、生命周期 `'a` 或逃逸分析**。
* LAINIR 降级默认公理：`Ref(T)` 下发 `ReadOnly + NonNull + Align(align_of(T))`；`Mut(T)` 下发 `NonNull + Align(align_of(T))`。**禁止对 `Mut(T)` 默认下发 `NoAlias**`（否则无 borrow checker 下同址双 `Mut` 会触发误优化）。
* `NoAlias` 仅在参数显式标注 `#[noalias]` 时下发，或由 `std::algo` 等库契约保证。
* 动态内存防悬空依赖 Arena/池的 64 位 Generation ID 运行期确定性 Trap，不靠静态借用检查。


2. **Value Type 4 项静态能力（不新增 `copy`/`linear`/`pin` 关键字）**
* `CAP_COPY`（自动推导）：标量、`Ref`/`Mut`/`Slice`，或全字段为 `Copy` 且无自定义 `drop` 的聚合类型。
* `CAP_RELOC`（默认开启）：所有类型默认支持按位破坏性移动；显式标注 `#[no_reloc]` 或含 `!CAP_RELOC` 字段（如自引用协程帧）时清 0，禁止 `reloc`。
* `CAP_ZERO`（静态校验）：全 0 位模式合法的类型（数值、`bool`、`Option(Ref/Mut)` 及全字段 `Zeroable` 聚合）；`Ref`/`Mut`/`Slice` 强制清 0。
* `CAP_LINEAR`（自动涌现）：存在 `T.drop` 且 `T.DropEffects != !{}` 时自动升级为 Linear，禁止静默丢弃。




3. **值类别与显式所有权公理**
* 仅 `Place`（左值）、`Value`（`prvalue` 就地构造配方）、`Uninit(T)`（未初始化槽位）三态，无 `xvalue`。


* **全场景显式 `reloc`（零例外）**：所有 `!Copy` 左值移交所有权（赋值、传参、构造、UFCS、`return reloc(x);`）一律显式写 `reloc(x)`。
* **匿名临时值寿命**：一律在当前完整语句的分号 `;` 处销毁，禁止隐式生命周期延长，禁止将临时值的 `Ref`/`Mut` 绑定到局部变量。
* **统一 `drop` 签名**：无论 Affine 还是 Linear，析构函数统一按值消费 `pub let drop = func(self: Self) !{ ... } -> ()`；废弃旧的 `auto_drop` 布尔开关。
* **`unpack(reloc(self))`**：拆解结构体字段并跳过外层 `drop`；若类型有自定义 `drop` 或存在非 `pub` 字段，仅限定义该类型的 `module` 内部可调用。


4. **工程与自举红线**
* 当前代码位于 `src/{backend, driver, frontend, kernel}`、`std/`、`tests/`、`tools/build/next_v3.lain`（无顶层 `driver/`/`frontend/`/`kernel/`，无旧 `legacy_v2.lain`）。
* 任何涉及 `src/` 的阶段完成后，必须验证 `build\build_runner.exe --bootstrap` 通过且 `stage2.c == stage3.c` 不动点一致。
* 严禁篡改测试用例断言以“凑通过”。



---

## 二、交接时的精确现状

### 已完成（含工作区未提交改动）

1. **能力位（Plan 1.1）**：`src/frontend/sema/ctx.lain` 已实现 `CAP_COPY`、`CAP_ZERO`、`CAP_RELOC`、`CAP_LINEAR` 与按类型 ID 缓存的递归计算函数 `ty_caps`；带析构且效应行非空自动置 `CAP_LINEAR`。
2. **内存原语主体（Plan 1.2 主体）**：
* `Uninit(T)` 已成为 `src/frontend/sema/hir.lain` 的正式类型；
* `init_at` 接收 `Ref`/`Mut`/`Uninit` 槽位并返回 `Mut(T)`；`drop_at` 返回 `Uninit(T)`；
* `deref` 作用在 `Uninit(T)` 上明确报错；`init_zero` 拒绝含引用字段的类型；探针验证已通过。


3. **`#[noalias]` 属性（Plan 1.4 部分）**：解析器已识别参数前 `#[...]`，`noalias` 已透传到 HIR 与 IR 别名声明；未知属性名会报未知属性。
4. **自举状态**：能力位 + `init_zero` 改动已跑通完整自举不动点（`stage2.c == stage3.c`）；**后续新增的 `Uninit` 类型化与 `#[noalias]` 仅编译了自身，尚未重跑自举不动点**。

### 当前最高优先级阻断缺陷

* **未知属性诊断死循环**：属性名写错（如 `#[bogus]`）时，编译器无限重复打印同一条未知属性诊断（10 秒刷出 48 万行、进程不退出）；正常语法错误只报一次即退出。**接手后必须第一优先修复**。

### 接手时需先核查的历史遗留项（上轮进度未明确标注是否已清）

新 Agent 动手前应花 2 分钟通过只读检查/运行确认以下 4 项现状：

1. `src/frontend/lower/emit.lain` 中 `Mut` 是否已撤销默认 `NoAlias` 并改为默认 `NonNull + Align`；
2. `src/frontend/lower/emit.lain` 中 `DropAt` 是否已真正调用 `T.drop`（而非仅求值地址）；
3. `tests/ir_verify_test.lain` 失效 `import` 及 4 个套件（`core`、`effects`、`value_raii`、`sync_thread_meta`）当前是否已全绿；
4. `tools/build/next_v3.lain` 是否已接入测试回归，以及合并编译 13 套件 >10 分钟的瓶颈是否仍存在。

---

## 三、分阶段详细执行计划

### Stage 0：立刻止血与自举锁定（第一单）

**目标**：修掉未知属性死循环，核查/补齐高危正确性漏洞，把已有改动锁进自举不动点。

1. **修复未知属性死循环**
* 位置：`src/frontend/ast/parser.lain`（`#[...]` 解析及其外层参数/声明循环）。
* 排查：确认未知属性报错分支是否与普通语法错误走同一中止路径；若做错误恢复，确保报错后词法游标完整消费到 `]` 之后，绝不原地死循环。
* 验收：编译含 `#[bogus]` 的探针，**仅打印 1 条诊断并在 1 秒内以非零码退出**。


2. **核查并修正 `MemAxiom` 与 `DropAt**`
* 检查 `src/frontend/lower/emit.lain`：确保 `Mut` 默认**不**发 `NoAlias`（只发 `NonNull + Align`），`Ref` 默认发 `ReadOnly + NonNull + Align`；`NoAlias` 仅由 `#[noalias]` 触发。
* 检查 `DropAt` 降级：确保真正查表调用 `T.drop`（若 `T` 为线性则参与效应检查），再返回原地址作为 `Uninit(T)`。


3. **重跑自举不动点**
* 执行 `build\build_runner.exe --bootstrap` 与 `build\lainc_stage2.exe --test`，确认 `stage2.c == stage3.c` 且 `--test` 退出码为 0。



---

### Stage 1：补齐 Phase 0 回归门禁（若核查发现仍有残留）

**目标**：让 `test.lain` 14/14 套件可加载、可编译、可运行，并接入构建脚本。

1. **修复失效路径导入**：更新 `tests/ir_verify_test.lain` 与 `examples/lib/self_hosted_pipeline_support.lain` 中指向已删除旧目录的 `import` 到 `src::kernel::{ir,vm}::*` 等真实路径。
2. **清掉剩余套件失败**：
* `tests/lang/core.lain:156`：修复模块限定枚举变体被误判为结构体字面量（`StructLitNotStruct`）；
* `tests/lang/effects.lain:157`：修复 `perform Raise.fail(v)` 报 `UnhandledEffect`；
* `tests/lang/value_raii.lain`：确认在 `Uninit` / `init_at` / `drop_at` 新实现下全绿；
* `tests/std/sync_thread_meta.lain:83`：打通 `macro(...)` 声明解析与 `src/driver/macros.lain` 在 `src/driver/pipeline.lain` 中的接入（或按新宏方案对齐）。


3. **编译性能与构建脚本**：排查合并编译 13 套件 >10 分钟的 O(N²) 热点（重点查 `checker.lain` 单态化去重与 `emit.lain` 扫描）；将回归测试接入 `tools/build/next_v3.lain` 并确保失败返回非零退出码。

---

### Stage 2：完成 Phase 1 剩余语义（Value Type & 纯指针闭环）

按以下 3 个独立子单依次推进，每完成一单验证一次 `--bootstrap`：

#### 子单 2.1：`#[no_reloc]` 与 `unpack(v)`（Plan 1.2 收尾）

* **`#[no_reloc]` 接线**：
* `src/frontend/ast/parser.lain`、`hir.lain`、`ctx.lain`：支持类型/结构体定义上的 `#[no_reloc]`；标注后清零 `CAP_RELOC`，含 `!CAP_RELOC` 字段的聚合类型自动清零 `CAP_RELOC`。
* `src/frontend/sema/checker.lain`：`reloc(x)` 遇到 `!CAP_RELOC` 类型直接报错；仍允许 `init_at` 就地构造与 `ref_of`/`mut_of`。


* **`unpack(v)` 原语**：
* 语义：接收结构体 `Value`（如 `unpack(reloc(self))`），按声明顺序拆解返回各字段所有权，**跳过外层结构体自身的 `drop**`。
* 封装边界：若目标结构体定义了自定义 `drop` 或存在非 `pub` 字段，仅限定义该结构体的同一 `module` 内部可调用，外部调用 `sema` 报错；无 `drop` 且全 `pub` 字段允许跨模块调用。
* 降级：`emit.lain` 直接拆出字段到目标槽位，不调用外层 `drop_fn`。



#### 子单 2.2：`sema` 级 `!Copy` 槽位 CFG 状态机（Plan 1.3）

* **涉及文件**：`src/frontend/sema/checker.lain`、`src/frontend/lower/drop.lain`、`src/frontend/lower/emit.lain`。
* **核心改动**：替换当前 41 行的扁平 `DropTracker`，将存活分析前移到 `sema` 并废弃 `auto_drop` 开关（统一以定义 `drop(self: Self)` 为准）：
1. 为每个 `!CAP_COPY` 局部 `Place` 维护 `Live` / `Moved` 状态；
2. **全场景显式 `reloc**`：`!CAP_COPY` 左值传值、赋值、构造、UFCS、`return reloc(x);` 均须显式 `reloc`，消费后置 `Moved`；
3. **重新赋值 `x = val;**`：`Moved` $\to$ 写入并复活为 `Live`；`Live` 且 `!CAP_LINEAR` $\to$ 先隐式 `drop` 旧值再写新值；`Live` 且 `CAP_LINEAR` $\to$ 编译报错；
4. **分支汇合（`if`/`match`）**：`CAP_LINEAR` 各分支状态不一致直接报错；`!CAP_LINEAR` 状态不一致时生成 1-bit `drop_flag` 供作用域退出时判断是否 `drop`；
5. **循环回边**：禁止未重新赋值的情况下跨迭代重复消费外层 `Place`；
6. **退出边（`}`/`return`/`break`/`!` 中止）**：`Live` 的 `!CAP_LINEAR` 按声明逆序插入 `T.drop`；`Live` 的 `CAP_LINEAR` 必须已 `Moved`（或在 `!` 中止边绑定合法 `on_abort` 同步清理块），否则报错；
7. **匿名临时值**：取 `ref_of`/`mut_of` 产生的匿名栈槽一律在语句分号 `;` 处销毁，禁止将其引用绑定到局部变量。



#### 子单 2.3：`Option(Ref/Mut)` 空指针优化与空切片哨兵（Plan 1.4 收尾）

* **涉及文件**：`src/frontend/sema/checker.lain`、`src/frontend/sema/ctx.lain`、`src/frontend/lower/emit.lain`、`std/option.lain`。
* **改动**：
* 布局层对 `Option(Ref(T))` / `Option(Mut(T))` 落实 8 字节空指针优化（`None == 0`，`Some == ptr`），并在 `ty_caps` 中为该特化置 `CAP_ZERO`；
* 确保空 `Slice(T)` / `MutSlice(T)`（`len == 0`）的 `ptr` 恒为 `align_of(T)` 非空对齐哨兵地址，不破坏 `NonNull`。



---

### Stage 3：Phase 2 —— IR / 后端补齐、元数据通道与 Core Coroutines

1. **一等 `Trap` 指令与 `continue` 复核**
* `src/kernel/ir/model.lain`、`verify.lain`、`src/backend/{c99,x64}.lain`、`src/kernel/vm/engine.lain`：新增 `Op::Trap(code)`；C99 后端落为独立 `lain_trap(uint64_t code)` 打印真实错误码并 `abort()`，取代吞错误码的实现。
* 复核 `emit.lain` 的 `lower_continue`：确认多参数循环严格先求值全部实参再统一回写槽位。


2. **最小通用元数据通道**
* 在 `Proc`（`src/kernel/ir/model.lain`）增加不透明 `meta: Vec(IrMeta)`，让前端通用装饰器（`#[loop.ivdep]`、`#[algo.multiversion]` 等）零特判透传到中后端；为全局数据段补 `section` 标注，预留 `embed_ir` 与 `NoEliminate` 钩子。


3. **Core Coroutines（Early Split）完善**
* 在 `emit.lain` 现有 `__coro_step` 状态机切分基础上补齐：
* 跨挂起点活性分析（非跨点变量留在 `step` 栈上，不进 `Frame`）；


* 互斥阶段 `enum/union` 槽位叠加控制帧体积；


* 自引用跨点帧自动清零 `CAP_RELOC`（零 `Pin<P>`，靠 `Uninit` + `prvalue` 在 `handle` 栈帧就地构造）；


* 挂起帧 `DropEffects` 自动取各挂起状态活变量 `DropEffects` 并集，含 Linear 变量时自动置 `CAP_LINEAR`。







---

### Stage 4：Phase 3 —— 标准库核心原语与高性能容器

1. **`std/mem.lain`**
* 实现 **`HeaderBuffer(Hdr, T)`**：编译期计算 `BASE_ALIGN = max(align_of(Hdr), align_of(T))` 与 `DATA_OFFSET = align_up(size_of(Hdr), align_of(T))`；运行时仅 8 字节单指针 `ptr: Mut(T)`；`drop` 带 `!{ std.MustConsume }` 自动为 Linear；提供 `alloc` / `header` / `header_mut` / `uninit_slot` / `as_slice` / `as_mut_slice` / `raw_base_ptr` / `free_raw`。
* 补齐 PMR 双槽位（`allocator` / `temp_allocator`）与 64 位 Generation ID 句柄校验。


2. **`std/collections/` 与 `std/sync.lain**`
* 基于 `HeaderBuffer` 派生 `ThinVec(T)`（8 字节瘦指针数组）、`Sds`（C ABI `\0` 兼容动态串）、`ArcSlice(T)`、`PacketBuf(ProtoHdr)`；
* 补齐 24 字节无自引用 SSO `String` 与策略化 `Rc`/`Arc`（`?{ Counter, can_weak }`）。


3. **`std/algo.lain` + `std/simd.lain` + 字符串插值**
* 扩展 `std/simd.lain`（当前仅 7 个 `u8x16` 原语）到数值向量（`f32x4`/`f64x2`/`i64x2`），在 `std/algo.lain` 提供带显式 `#[noalias]` 的 `algo.map` / `algo.zip_map` / `algo.reduce`；
* 在 `std/` 实现安全的格式化/字符串插值（避开旧局部缓冲悬垂），打通 `examples/overhaul_showcase.lain`（预期退出码 126）。



---

### Stage 5：Phase 4 —— 性能工程、工具链与文档同步（中长期）

1. **自研 PGO**：LAINIR 结构化计数插桩 + `.lprof`（带 `tree_hash`）$\to$ IR 精准内联、C99 `likely`/`hot`/`cold` 与函数重排。
2. **库级按需 JIT（`std::jit`）**：基于 `embed_ir` 实现 `#[jit.specialize(...)]` 与 `#[jit.profile]`（预热冻结 + W^X 降级）。
3. **质量与 IDE**：建立 VM / C99 parity 回归套件；在 `tools/lain_lsp.lain` 落地声明级红绿增量缓存（分离 `verified_at` 与 `updated_at` 回溯）；同步已脱节的 `src/frontend/PLAN.md`、`src/kernel/PLAN.md`、`docs/README.md`。



---

## 四、新 Agent 接手后的第一步动作

新 Agent 启动后，**先执行以下 3 步对齐现状，再开始 Stage 0 编码**：

1. 运行 `git status -sb` 与 `git diff --stat`，读取当前工作区已做的 `ctx.lain`/`hir.lain`/`parser.lain`/`checker.lain`/`emit.lain` 改动；
2. 用含 `#[bogus]` 的最小探针复现并定位未知属性死循环的精确位置（`src/frontend/ast/parser.lain`）；
3. 核查“二、交接时的精确现状”中列出的 4 项历史遗留状态，确认无误后直接按 **Stage 0 → Stage 1 → Stage 2** 顺序逐单闭环推进。