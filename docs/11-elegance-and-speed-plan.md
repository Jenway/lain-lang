# Lain-Lang 代码优雅度与编译速度演进计划（Phase G）

> **基线提交**：`c2544a0` (`master`)  
> **更新日期**：2026-12-25  
> **前置完成**：[docs/10-staged-context-evolution-plan.md](10-staged-context-evolution-plan.md) 全部阶段（Phase A–F.3）已闭环，`tests/runner.lain` 66/66 通过，`stage2.c == stage3.c` 不动点通过。

---

## 1. 实测基线（基于 `c2544a0`）

### 1.1 编译速度基线（自编译 `src/driver/cli.lain`，43,844 行 / 1,871 IR proc / 463,874 IR inst）
- **总墙钟耗时**：`1,197 ms`（no-opt）/ `1,255 ms`（`--opt`）
- **阶段拆分（no-opt）**：
  - `loader + read`：`88 ms`（7%）
  - `expand + parse`：`153 ms`（13%）
  - **`sema`：`688 ms`（56%，主瓶颈）**
  - `lower + verify`：`66 ms`（5%）
  - `opt`（多线程）：`125 ms`（11%）
  - `c99_emit`：`40 ms`（4%）
- **内存分配**：峰值 RSS `173 MB`，累计堆分配 **`710 MB / 334,933 allocs / 339,280 frees`**。

### 1.2 代码质量基线（`std/` + `src/`，125 文件 / 43,844 行）
- `let` vs `let mut`：`10,038` vs `1,758`（可变绑定占比 `14.9%`）
- `loop`：`1,143` 处，其中仅 `20` 处使用有状态 `loop (...)`，`520` 处为 `let i_end = ...; let mut i = 0; loop { ... }`
- `deref(...)`：`725` 处（仅 `src/frontend/ast/parser.lain` 就有 `98` 处 `deref(ctx.out).xxx`）
- 超 120 列压缩行：`1,202` 行
- 最大 4 个前端文件：
  - `src/frontend/sema/types.lain`：`3,628` 行
  - `src/frontend/sema/checker.lain`：`2,362` 行
  - `src/frontend/lower/emit.lain`：`1,829` 行
  - `src/frontend/expand/macros.lain`：`1,711` 行

---

## 2. 分阶段实施路线（Phase G.1 → G.4）

每阶段独立完成自举不动点（`stage2.c == stage3.c`）、刷新 `bootstrap/lainc.lir`、通过全量 `tests/runner.lain` 并原子提交。

### Phase G.1：消除日常语法摩擦
1. **语句级有参 `loop (...)` 支持无值 `break;`**
   - 触点：`src/frontend/sema/stmt_check.lain`、`src/frontend/lower/emit.lain`。
   - 规则：当带参数的 `loop (s0: T0 = init0, ...)` 中出现无值 `break;` 时，将循环结果类型推导为 `Void`（不再强报 `BreakNeedsValue`）；若出现带值 `break (v);` 则仍按值类型统一校验。
   - 收益：计数与状态机循环可直接写成 `loop (i: u64 = 0) { if i >= n { break; } ... continue (i + 1); }`，变量作用域严格收口在循环内，不再需要 `let mut i` 与外层 `{ ... }` 防重名。
2. **嵌套 `Ref`/`Mut` 字段访问自动解引用**
   - 触点：`src/frontend/sema/checker.lain`（`Expr::Field` 读取与赋值）、`src/frontend/lower/emit.lain`（字段地址计算）。
   - 规则：对 `Ref(T)` / `Mut(T)` 值执行 `.field` 时自动解引用（支持字段本身是 `Ref`/`Mut` 的链式 `.field` 如 `ctx.out.params`），纯标量指针读写仍保留显式 `deref(p)`。
   - 清理：消除 `src/frontend/ast/parser.lain` 及 `std/`、`src/` 中的冗余 `deref(x).y`。
3. **验收门禁**：新增正向测试覆盖 void `loop (...)` + 嵌套 `Mut` 字段自动解引用；全量 `tests/runner.lain` 100% 通过 + `stage2.c == stage3.c`。

### Phase G.2：编译速度冲刺（1.20 s → ≤ 0.65 s）
1. **Sema 细粒度 `--bench` 剖析**：在 `populate_module`、`check_bodies`、`instantiate_generic`、`eval_all_consts`、`resolve_type` 加细粒度计时 span，实测定位前 3 热点。
2. **前端接入 `Arena` + `ScratchGuard`**：将 `Parser`、`MacroExpand`、`Sema` 中生命周期一致的临时 `Vec` 与侧表切到 Phase D.1 的 `Arena`，将 `alloc_calls` 从 33.5 万次压降至 ≤ 10 万次。
3. **击穿 Sema 热点**：针对实测最慢子项优化（泛型缓存命中、符号查找、重复布局计算或只读并行检查）。
4. **验收门禁**：`--bench` 实测自编译墙钟耗时显著下降（目标 ≤ 0.65 s），`stage2.c == stage3.c` + 全量测试通过。

### Phase G.3：巨型前端文件拆薄与代码纯化
- `src/frontend/sema/types.lain`（3,628 行）→ 拆出 `generic_inst.lain`、`mod_populate.lain`、`dyn_sig.lain`。
- `src/frontend/sema/checker.lain`（2,362 行）→ 拆出 `call_check.lain`、`expr_check.lain`。
- `src/frontend/lower/emit.lain`（1,829 行）→ 拆出 `coro_lower.lain`、`agg_lower.lain`。
- 统一 `sema/` 内部走 `@{ sema_ast, sema_ctx }` 减少手工透传，并将 `src/` 中典型伪可变 `let mut x = 0; if ... { x := ... }` 纯化为 `let x = if ...`。

### Phase G.4：格式化与 `lainc --tidy` 常态化门禁
- 使用 `lainfmt` 统一规范全仓排版，扫平超 120 列压缩单行。
- 为 `lainc --tidy` 增加规则：检测“从未修改的 `let mut`”与“可消除的 `deref(x).y`”。
- 完成最终自举不动点、刷新 `bootstrap/lainc.lir` 与全量验收。

---

## 3. 进度总表

- [x] **Phase G.1**：void 有参 `loop (...)` 无值 `break;` + 嵌套 `Ref`/`Mut` 自动字段解引用 + 清理 300 处冗余 `deref(x).y`（`runner` 66/66，`stage2.c == stage3.c` + `bootstrap/lainc.lir` 刷新）
- [x] **Phase G.2**：前端 `Arena` 化（55 处高频 `Vec`/`Scope` 切入 `sema_arena`，`alloc_calls` 335k → 257k）+ 修复 `ownership.lain` `slot_push_snap` O(N²) 退化（`sema` 688 ms → 135 ms，**5.1× 提速**；全量自编译 1,197 ms → **695 ms**，`stage2.c == stage3.c` + `runner` 66/66）
- [x] **Phase G.3**：拆分 `coro_analysis.lain`（自 `emit.lain`）、`hir_purity.lain`（自 `types.lain`），采用 Phase G.1 `loop (...)` 风格重写
- [x] **Phase G.4**：为 `lainc --tidy` 新增 `redundant_deref_field` 规则 + 完成最终自举不动点（`stage2.c == stage3.c`）、刷新 `bootstrap/lainc.lir` 与 66/66 验收
