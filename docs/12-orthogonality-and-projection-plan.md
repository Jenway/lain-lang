# Lain-Lang 正交性补齐与投影统一实施计划（Phase H）

> **基线提交**：`68ac872` (`master`)  
> **更新日期**：2026-12-25  
> **设计溯源**：融合 CPL (1963) 的 L-value / R-value 严格二分与 ALGOL 68 的 $m \times n$ 正交性，严守“零隐式 Coercion”与“小核心”底线。  
> **当前门禁**：`tests/runner.lain` 66/66 通过，`stage2.c == stage3.c` 不动点通过，全量自编译 `621 ms`（no-opt）/ `680 ms`（`--opt`）。

---

## 1. 设计目标与硬红线

### 1.1 两条正交设计原则
1. **编译期值参数一等正交（NbE：Normalization by Evaluation）**：
   - 不引入 Rust 式独立 `const generics` 语法；在 `Array(T, expr)`、`Simd(T, expr)`、`func(..., N: u64) -> Module` 中直接支持编译期常量表达式（字面量、`ConstVal`、`size_of(T)`、`target::vec_lanes(T)`、算术表达式）。
   - 类型等价性严格基于求值后的规范值：`Array(f32, 2 + 2)`、`Array(f32, 4)`、`Array(f32, target::vec_lanes(f32))` 归约为同一个 `TypeId`。
2. **投影（Projection）与值操作（Value Op）精确分界**：
   - **位置投影**（`.field`、`[idx]`、方法接收者）统一自动穿透 `Ref(T)` / `Mut(T)`，并严格传递只读约束（路径上只要经过 `Ref`，即不可作为 `:=` 左值）。
   - **值操作与赋值**（`deref(p) + 1`、`deref(p) := v`、`p := q`）永远显式，绝不引入 ALGOL 68 式隐式 widening / deproceduring / 隐式 `reloc`。

---

## 2. 分阶段实施路线（Phase H.1 → H.3）

### Phase H.1：投影自动解引用统一到 `[idx]` + `Ref` 只读拦截
- **Sema 投影统一**（`src/frontend/sema/hir_builders.lain`）：
  - `finish_index_expr` 若 `base` 类型为 `Ref(Inner)` 或 `Mut(Inner)` 且 `Inner` 为 `Array` / `Slice` / `MutSlice`，自动解引用后完成下标投影。
- **Sema 只读拦截**（`src/frontend/sema/stmt_check.lain`）：
  - `target_base_is_mutable` 同时沿 `Field` 和 `Index` 链向上检查：遇到 `Ref(_)` 立即返回 `false`（拦截为 `ImmutableAssign`），遇到 `Mut(_)` 或 `MutSlice` 才放行写入。
- **Lowering 同步**（`src/frontend/lower/emit.lain`）：
  - 确认 `Index` 在 `address_of` 与 `lower_expr` 正确处理 `Ref(Array/Slice)` / `Mut(Array/Slice)`。
- **清理与验收**：
  - 清理仓库中冗余的 `deref(x)[i]`；
  - 新增负向测试 `tests/fail/27_ref_index_assign.lain`（拦截写入 `Ref(Array)` / `Ref(Struct)`）与正向测试；
  - 跑通 `stage2.c == stage3.c` + `tests/runner.lain`。

### Phase H.2：编译期值参数正交性（NbE 统一求值）
- **编译期长度求值器**（`src/frontend/sema/types.lain`）：
  - 升级 `array_len_arg` 支持编译期表达式求值（整数字面量、`ConstVal` 标识符、模块常量路径、`size_of(T)`、编译期纯函数调用如 `target::vec_lanes(T)`、以及二元算术 `+ - * /`）。
- **模块/类型构造器支持值参数**（`src/frontend/sema/{types,inst_cache,ctx}.lain`）：
  - `enter_generic_inst` / `resolve_inst_args` 支持 `u64` / `i64` / `u32` / `bool` 形参，编译期求值后编码进 `InstCache` 键，并在实例化作用域绑定为 `SymKind::ConstVal`。
- **验收门禁**：
  - 新增 `tests/orthogonality.lain`（覆盖 `Array(f32, 2 + 2) == Array(f32, 4)`、`Simd(T, target::vec_lanes(T))`、泛型模块 `RingBuf(T, 8)`、嵌套 `Mut(Array)` 投影）；
  - 跑通 `stage2.c == stage3.c` + `tests/runner.lain`。

### Phase H.3：吃自己的狗粮（重构 `std/algo.lain` & `std/mem.lain`）+ 终局验收
- 重构 `std/algo.lain`：
  - `VecAlgo(T: Type)` 自动推导 `let W: u64 = target::vec_lanes(T); let Vec = Simd(T, W);`（同时保留 `VecAlgoW(T: Type, W: u64)` 供自定义宽度使用）；
  - 栈缓冲尾块从硬编码 `Array(u64, 8)` 回归精确的 `Array(T, W)`。
- 强化 `std/mem.lain`：提供定长 `StackFallback(N: u64)` 栈分配器构造器。
- 全量验收：`stage2.c == stage3.c`、刷新 `bootstrap/lainc.lir`、`tests/runner.lain` 100% 通过、`--bench` 确认编译速度不退化（保持 ≤ 0.65 s）。

---

## 3. 进度总表

- [x] **Phase H.1**：`[idx]` 投影自动解引用 + `Ref` 只读写入拦截 + `tests/fail/27_ref_index_assign.lain`（`runner` 67/67，`stage2.c == stage3.c` + `bootstrap/lainc.lir` 刷新）
- [x] **Phase H.2**：`Array(T, expr)` / `Simd(T, expr)` / `[v; expr]` NbE 编译期求值 + `func(..., N: u64) -> Module/Type` 值参数正交化 + `tests/orthogonality.lain`
- [x] **Phase H.3**：`std/algo.lain` 回归 `VecAlgo(T)` / `VecAlgoW(T, W)` + 精确 `Array(T, W)` 尾块 + 终局验收（`runner` 69/69，`stage2.c == stage3.c` + `bootstrap/lainc.lir` 刷新）
