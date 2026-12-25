# Lain-Lang 新前端（`frontend2`：无 HIR 直出 LAINIR）架构规范与实施 Spec

> **状态**：Ready for Review（确认后立即启动 M1 实现）  
> **基线提交**：`e1f6516` (`master`)  
> **更新日期**：2026-12-25  
> **核心决策**：**彻底取消 HIR 中间树**，全编译器收口为极简两层架构 **`Source → Ast → LAINIR`**。  
> **瘦身目标**：从零重写 `src/frontend2/`，取代现有 `src/frontend/{syntax,expand,ast,sema,lower}/`（合计 **17,334 行**），总行数压减至 **≤ 6,500 行（-62%）**，单文件硬上限 **≤ 600 行**，前端+降级总耗时从 **~360 ms** 压至 **≤ 150 ms**。

---

## 1. 为什么砍掉 HIR，采用“两层表示”？

现有前端经过 4 套全量数据结构（`RawAst → AstModule → HirModule → IrModule`），其中 `HirModule`（`hir.lain` 683 行 + `emit.lain` 1,716 行 + `sema/` 中 300+ 处打包解包）是代码膨胀与接口腐败的根源：
- 每加一个语言特性要改 3 套树（AST / HIR / LAINIR）；
- 几十万个单态化 `HirExpr`/`HirStmt` 节点只在内存里建一遍、被 `lower` 读一遍就扔；
- `HirModule` 成了两头不靠岸的泄露抽象（既留着 `Match`/`Handle`/`ContextBlock`，又塞着 `val_global`/`is_param`/`link_name`）。

**砍掉 HIR 后的端到端架构**：
```
Source (Slice<u8>)
   │  L1: lex.lain + macro.lain          (无宏 O(1) 直通)
   │  L2: ast.lain + parser.lain         (扁平 SoA Ast，零历史废字段)
   ▼
  Ast  (纯语法树，~250 行定义)
   │  L3: state / types / eval / row     (统一 CtVal NbE + 单一 RowKind)
   │  L4: resolve / inst / dyn_sig / ownership / emit_*  (边类型检查边直出 LAINIR)
   ▼
 LAINIR (现有 kernel::ir::model::IrModule — Verify / Opt / C99 / x64 / LLVM / VM 零改动)
```

---

## 2. 硬约束与验收红线

| 维度 | 硬指标 |
|---|---|
| **代码规模** | 完整 `src/frontend2/`（含词法、宏、解析、类型/所有权、直接 LAINIR 发射）**≤ 6,500 行**（取代旧 17,334 行，**-62%**）；单文件 **≤ 600 行**；单行 **≤ 110 列** |
| **代码风格** | 100% `@{}` 隐式上下文（`@{ ps }` / `@{ fe }`，零 `(ast, ctx)` 手工透传）；100% `loop (...)`；零冗余 `deref(x).y` |
| **内存与速度** | 前端内部 `SysAlloc` 调用 = **0**（全量走 `fe_arena`）；自编译前端+降级总耗时 **≤ 150 ms**（全量自编译目标 **≤ 450 ms**），峰值 RSS 显著下降 |
| **唯一出口契约** | `frontend2::compile_to_ir(source, entry, target_os, mod_prefix, ir_out) -> ()`，输出完全合法且通过 `kernel::ir::verify` 的 `IrModule` |
| **正确性门禁** | 全部 **27 项 `tests/fail/01..27`** 精确匹配错误码；全部 **42 项正向/示例/三端 parity** 通过；`stage2.c == stage3.c` 字节级不动点通过 |
| **零兼容退路** | M6 切换完成后**彻底删除**旧 `src/frontend/`（17,334 行）与 `--fe2` 开关，并将 `fmt`/`tidy`/`graph` 切到 `frontend2::ast` + `IrModule` |

---

## 3. 无 HIR 直出 LAINIR 的 5 项核心机制

### 3.1 `Val` 双向检查与单趟发射（消灭 `HirExpr`/`HirStmt`）
每个表达式检查函数直接接收期望类型并返回检查结果与 LAINIR 值：
```lain
let Val = struct {
  id: ValId,        // LAINIR SSA 值（Void/发散时为 0）
  ty: TypeId,       // 静态语义类型
  addr: ValId,      // 若为左值/聚合，保留地址槽，避免重复计算
  is_place: bool,   // 用于 ImplicitReloc / 赋值左值检查
  diverged: bool,   // return / break / continue / perform(Never)
};
```
- `check_expr(eid: ExprId, want: Option(TypeId)) @{ fe } !{ OomErr, FeFail } -> Val`：
  - 一趟完成：类型检查 → 期望类型推导（`Some(x)`/`None`、整数字面量、浮点字面量 `3.14`、数组/结构体字面量、闭包返回）→ 直接向当前 `ProcBuilder` 发射 LAINIR 指令！
  - 彻底消灭 38 种 `HirExprKind` 与 27 个 HIR `Vec`。

### 3.2 统一编译期值模型 `CtVal`（NbE：Normalization by Evaluation）
```lain
let CtVal = enum {
  Ty(TypeId),
  Mod(u32),
  Sig(u32),
  Eff(u32),
  Int(u64),
  Bool(bool),
  EffRow(Range32),
  CtxRow(Range32),
};
```
- 泛型函数、泛型类型、泛型模块、泛型效应全部走**同一条** `instantiate(gidx, args: Slice(CtVal), wits)` 管道；
- `Array(T, expr)`、`Simd(T, expr)`、`[v; expr]`、`func(..., N: u64) -> Module/Type` 全部通过 `eval.lain` 规范化为 `CtVal::Int(v)`，天然结构等价；
- 通用编译期函数求值（如 `let PolicyWord = policy_word(6)`）直接将目标函数直降到临时 `IrModule` 交 `kernel::vm` 求值，不再绕 HIR；
- 泛型模块内定义的 `sig` 携带 `owner_mod_idx`，自动隔离不同实例化。

### 3.3 单一 `RowKind` 引擎（`row.lain`）
`EffectRow`（`!{ E, ..r }`）与 `ContextRow`（`@{ c, ..r }`）的解析、展开、去重、子集检查与行多态统一由 `RowKind::Effect | RowKind::Context` 参数化处理，消除 ~900 行镜像代码。

### 3.4 函数局部 `SlotTable` 与 Drop 同源（`ownership.lain`）
每个函数进入时 `reset()`，按函数局部索引 `0..local_count` 同步维护：
- 所有权状态（`UNINIT`/`LIVE`/`MAYBE`/`MOVED`）、可变性（`is_mut`）、循环深度、`abort_ok`；
- 对应的 LAINIR `slot: ValId` 与 `drop_flag: ValId`；
- 作用域退出、`return`、覆盖赋值、`perform` 异常路径直接由同一模块发射 `drop` 调用与检查 `LinearNotConsumed` / `LinearAcrossAbort` / `LinearBranchMismatch` / `OverwriteLinear` / `ImmutableAssign`，**语义检查与 Drop 发射永不同步漂移**。

### 3.5 协程状态机直降（无 HIR 两趟分析，`coro.lain`）
在发射函数体前，对 AST 函数体做极轻量单函数扫描 `ast_has_perform(ast, body)`（~40 行）：
- 99% 无 `perform` 函数走直出快路径；
- 含 `perform` 的协程函数在 `coro.lain` 里直接按 AST 划分挂起区间、分配紧凑协程帧槽位，并直接向 `ProcBuilder` 发射 `switch(state)` 状态机 IR。

### 3.6 `libcache` 预编译库直连
检查函数体前直接按规范符号名查 `prebuilt_libs`；命中则只声明 `extern Proc` 跳过整个函数体检查与发射，直接省掉该函数的全部前端耗时。

---

## 4. 完整模块清单与行数预算（16 文件，合计 ≤ 6,500 行）

| 层次 | 文件（`src/frontend2/`） | 职责 | 行数上限 |
|---|---|---|---:|
| **L1 词法/宏** | `lex.lain` | Span、Token（含浮点字面量）、扁平 TokenTree 扫描器 | 380 |
| | `macro.lain` | `macro` 声明展开器（无宏 O(1) 直通） | 580 |
| **L2 AST/语法** | `ast.lain` | 精简扁平 SoA `Ast`（无 `LoopExpr.cond` 等历史废字段） | 240 |
| | `parser.lain` | Pratt 表达式 + 声明/语句递归下降解析器（`@{ ps }`） | 580 |
| **L3 核心内核** | `state.lain` | `FeCtx`、`Val`、`CtVal`、`Scope`、`HashIndex`、`@{ fe }`、错误诊断 | 380 |
| | `types.lain` | 类型 intern、等价/兼容、`size/align/caps`、Struct/Enum 布局、IR `Ty` 映射 | 460 |
| | `eval.lain` | NbE 常量求值、`comptime if/for`、反射、VM 编译期求值桥接 | 420 |
| | `row.lain` | 统一 `EffectRow` / `ContextRow` 解析与行多态 | 280 |
| **L4 语义+直降** | `resolve.lain` | 模块路径、`use`/`open`、Pass 1 预声明、Pass 2 签名/布局与 `Proc` 预注册 | 460 |
| | `inst.lain` | 统一泛型实例化（Fn/Type/Module/Effect）+ `InstCache` + `?{}` Witness | 520 |
| | `dyn_sig.lain` | `dyn Sig` 对象安全校验、16B 胖指针、vtable 与 thunk 直降 | 360 |
| | `ownership.lain` | 函数局部 `SlotTable`、仿射/线性、`reloc`、只读 `Ref` 拦截、Drop 发射 | 320 |
| | `expr.lain` | 双向表达式检查 + 直降 LAINIR（字面量/算术/投影/聚合/`if`/`match`/`loop`） | 550 |
| | `call.lain` | 函数/方法/UFCS/闭包/泛型调用 + `#vec<W, T>` 等内建 intrinsics 直降 | 500 |
| | `stmt.lain` | `let`/`let mut`/`:=`/并行赋值、`return`/`break`/`continue`/`on_abort` 直降 | 300 |
| | `effects_coro.lain` | `perform`/`handle`/`resume`、协程状态机直降、闭包捕获、ContextBlock、`extern`/`#[export]` ABI 桥接 + `compile_to_ir` 入口 | 520 |
| **总计** | **16 个单职责小文件** | **端到端 `Slice(u8)` → `IrModule`（零 HIR）** | **≤ 6,850（目标 ≤ 6,500）** |

> 对比旧前端 `src/frontend/`（`syntax` + `expand` + `ast` + `sema` + `lower` = **17,334 行**）：净删 **~10,800 行（-62%）**。

---

## 5. 6 里程碑推进与 Flag-Day 硬切

开发期间在 `src/frontend2/` 独立演进，在 `cli.lain` / `pipeline.lain` 挂临时 `--fe2` 开关，保持现有 `build/lainc.exe` 与 69/69 测试全程绿色：

1. **M1 — 词法 + 解析器闭环**：落地 `lex.lain`、`ast.lain`、`parser.lain`，用 `--fe2` 解析全仓 100% `.lain` 文件（`std/` + `src/` + `tests/` + `examples/`）达到 **0 错误**。
2. **M2 — 宏 + 核心直降闭环**：落地 `macro`、`state`、`types`、`resolve`、`expr`、`stmt`、`call`（基础类型、控制流、循环、数组、投影、浮点字面量），`--fe2` 跑通 `tests/smoke.lain`、`tests/layout_ptr.lain`、`tests/f2_syntax.lain`。
3. **M3 — 所有权、Drop、效应与协程**：落地 `ownership`、`row`、`effects_coro`，`--fe2` 跑通 `tests/ownership.lain`、`tests/effects_coro.lain` 与 `tests/fail/01..15, 24, 26, 27`。
4. **M4 — 泛型、Witness、`dyn Sig`、Staged Context、NbE 与 SIMD**：落地 `eval`、`inst`、`dyn_sig` 与 `#vec<W, T>`，`--fe2` 跑通 `tests/dyn_sig_witness.lain`、`tests/staged_*.lain`、`tests/ctx_*.lain`、`tests/dual_arena.lain`、`tests/simd_vec.lain`、`tests/vec_algo.lain`、`tests/orthogonality.lain` 与 `tests/fail/16..23, 25`。
5. **M5 — 全量 69/69 回归 + 自编译**：`--fe2` 跑通全部 **69/69 测试**（含全部 `examples/` 与三端 parity），并用 `--fe2` 成功自编译 `lainc` 本体。
6. **M6 — Flag-Day 零兼容硬切**：
   - 将 `fmt.lain`、`tidy.lain`、`graph.lain`、`libcache.lain` 切到 `frontend2::ast` + `IrModule`；
   - **彻底删除**整个旧 `src/frontend/`（17,334 行）和 `--fe2` 开关；
   - 验证 `stage2.c == stage3.c` 字节级不动点、刷新 `bootstrap/lainc.lir`、`tests/runner.lain` 69/69 通过、`--bench` 验证前端总耗时 ≤ 150 ms。
