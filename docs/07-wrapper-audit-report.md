# `src/` 望远镜式转发与冗余包装函数调查报告

调查依据：`docs/07-wrapper-audit-proposal.md`。本轮严格只读，未修改任何 `.lain` 源码，未运行 `build_runner.exe` 或任何编译、测试构建。

## 1. 统计概览

| 指标 | 数值 |
| --- | --- |
| 扫描 `.lain` 文件总数 | 180（`src/` 63 个，其余位于 `std/`、`tests/`、`tools/`、`bootstrap/`、`examples/`） |
| `src/` 顶层函数定义总数 | 764 |
| 候选总数 | 103 |
| 零外部调用（可安全删除） | 19（其中 1 个 `resolve_type_raw` 以函数值形式被 3 处引用，判定保留；实际可删除 18 个） |
| 单调用点 | 35（10 个可内联或删除，25 个为真实实现或语义名，保留） |
| 多调用点 | 49（保留，部分可由策略结构体或枚举参数收敛） |
| 死链连带删除 | `some_mk`（2 个调用点均为已死函数），合计可删函数 19 个 |

候选来源分布：命名族后缀匹配 41 个，单条 `return` 调用体 41 个，单条裸调用体 10 个，三行以内薄壳补充扫描 11 个。

## 2. 调查方法

候选判定采用三条规则，命中任一即进入清单：

1. 函数名带 `_with_target_alloc`、`_with_target`、`_with_alloc`、`_core`、`_impl`、`_ex`、`_raw`、`_common`、`_default`、`_simple`、`_inner`、`_ext`、`_policy`、`_fast`、`_pool`、`_opts` 后缀。
2. 函数体仅有单条 `return` 语句且返回表达式以函数调用开头（含 `a(...) or b(...)` 形式的谓词组合与 `!` 传播），或函数体仅有单条裸调用语句。
3. 函数体不超过 3 条语句，且调用了与自身名字共享 8 字符以上前缀的近亲函数（用于捕捉 `*_proc` 与 `*_with_scratch`、`*_with_prefix` 这类后缀表未覆盖的望远镜家族）。

以下形式不计入候选：函数体为纯 `match` 表达式、字面量、位运算、字段投影的单行函数（例如 `void_t`、`no_name`、`is_vec128_ty`、`os_code`、`mix64`）。这类函数是访问器或谓词，删除后只会把表达式复制到每个调用点。

调用数统计口径：

- 统计范围覆盖 `src/`、`std/`、`tests/`、`tools/`、`bootstrap/`、`examples/` 全部 `.lain` 文件。
- 匹配 `NAME(` 且排除标识符前紧邻 `[A-Za-z0-9_]` 的情况，`mod::name(` 形式的限定调用计入。
- 排除该函数自身的定义行与 `use import(...)` 行。
- 另做一次标识符引用统计（包含不带括号的函数值引用），用于识别 `resolve_type_raw`、`check_expr_cb_wrap` 这类作为回调传递的函数。

## 3. 分类结论

### 3.1 可安全直接删除（18 个，另 1 个死链成员）

零外部调用且零标识符引用，共 19 处匹配，其中 `resolve_type_raw` 通过函数值传入 `check_module_sig_with` 与 `search_witness_mod` 共 3 处，属于回调，保留。剩余 18 个为死函数：

| 函数名 | 定义位置 | 备注 |
| --- | --- | --- |
| `new_ctx` | `src/frontend/sema/ctx.lain:169` | `pub`，模块内无导入 |
| `some_u64` | `src/frontend/sema/intrinsics.lain:113` | 死簇成员 |
| `some_bool` | `src/frontend/sema/intrinsics.lain:116` | 死簇成员 |
| `lib_table_has_sym` | `src/driver/libcache.lain:242` | `pub`，`pipeline.lain` 只导入 `libcache` 模块本身 |
| `compile_unit_to_ir` | `src/driver/pipeline.lain:470` | 私有包装，转发 `compile_unit_to_ir_ex` |
| `optimize_proc_with_opts` | `src/kernel/ir/opt.lain:76` | `pub {}` 块成员 |
| `optimize_proc` | `src/kernel/ir/opt.lain:80` | `pub {}` 块成员 |
| `optimize_module_with_opts` | `src/kernel/ir/opt.lain:198` | `pub {}` 块成员 |
| `optimize_module_with_pool` | `src/kernel/ir/opt.lain:202` | `pub {}` 块成员 |
| `optimize_module` | `src/kernel/ir/opt.lain:210` | `pub {}` 块成员 |
| `decode_lir` | `src/kernel/ir/codec.lain:353` | `pub`，转发 `decode_lir_with_entry` |
| `axiom_proc` | `src/kernel/ir/opt/axiom.lain:194` | `pub`，转发 `axiom_proc_with_scratch` |
| `gvn_proc` | `src/kernel/ir/opt/gvn.lain:173` | `pub`，转发 `gvn_proc_with_scratch` |
| `licm_proc` | `src/kernel/ir/opt/licm.lain:158` | `pub`，转发 `licm_proc_with_scratch` |
| `mem2reg_proc` | `src/kernel/ir/opt/mem2reg.lain:406` | `pub`，转发 `mem2reg_proc_with_scratch` |
| `propagate_proc` | `src/kernel/ir/opt/prop.lain:222` | `pub`，转发 `propagate_proc_with_scratch` |
| `dce_proc` | `src/kernel/ir/opt/prop.lain:302` | `pub`，转发 `dce_proc_with_scratch` |
| `renumber_proc` | `src/kernel/ir/opt/prop.lain:382` | `pub`，转发 `renumber_proc_with_scratch` |

连带删除：`some_mk`（`src/frontend/sema/intrinsics.lain:110`）当前有 2 个调用点，两处均位于 `some_u64` 与 `some_bool` 内，删除死簇后 `some_mk` 一并归零。

删除 `optimize_proc_with_opts` 与 `optimize_proc` 之后，`optimize_proc_with_policy`（`opt.lain:70`）的 2 个调用点全部消失，进入第二轮可删除清单。

### 3.2 单调用点内联（10 个）

判定标准：唯一调用点只补常量默认值（`Allocator::system()`、`host_os()`、`""`、`false`、`Option::none()`、`InlineScheduler`），或者全部实参原样透传。

| 函数名 | 定义位置 | 调用数 | 转发目标 | 建议动作 |
| --- | --- | --- | --- | --- |
| `check_module_with_target` | `src/frontend/sema/checker.lain:1041` | 1 | `check_module_with_target_alloc` | 删除，调用点 `checker.lain:1048` 补 `Allocator::system()` |
| `sema_err_kind` | `src/frontend/sema/ctx.lain:171` | 1 | `enum_name` | 删除，调用点 `ctx.lain:181` 改为 `enum_name(k)` |
| `lower_err_kind` | `src/frontend/lower/emit.lain:22` | 1 | `enum_name` | 删除，调用点 `pipeline.lain:228` 改为 `enum_name(e)` |
| `trap_kind` | `src/kernel/vm/trap.lain:32` | 1 | `enum_name` | 删除，调用点 `trap.lain:37` 改为 `enum_name(reason)` |
| `lower_module_with_prefix` | `src/frontend/lower/emit.lain:1094` | 1 | `lower_module_core` | 删除，4 个实参原样透传，调用点 `pipeline.lain:214` 直连 `lower_module_core` |
| `lower_procs_inline` | `src/frontend/lower/emit.lain:1034` | 1 | `lower_procs_with` | 删除，调用点 `emit.lain:1038` 自建 `InlineScheduler` |
| `check_module_sig` | `src/frontend/sema/types.lain:1798` | 1 | `check_module_sig_with` | 删除，调用点 `types.lain:906` 补 `explain` 与 `resolve_type_raw` |
| `module_matches_sig` | `src/frontend/sema/types.lain:1810` | 1 | `check_module_sig_with` | 删除，调用点 `types.lain:905` 补 `false` 与 `resolve_type_raw` |
| `read_source_file` | `src/driver/cli.lain:26` | 1 | `fs::read_all_file` | 删除，调用点 `cli.lain:46` 直连 `fs::read_all_file` |
| `run_expand_body` | `src/driver/pipeline.lain:321` | 1 | `expand_with_macros` | 删除，4 个实参原样透传，调用点 `pipeline.lain:328` 直连 |

### 3.3 多调用点保留与合并评估（49 个）

`context` 或 options 结构体能否收敛，逐族结论如下：

- `opt.lain` 的 `optimize_module_with_policy` 与 `optimize_module_with_policy_pool`（各 4 与 2 调用）：函数体结构同构，差异在于调度的效果行类型（`InlineScheduler` 属于 `exec::InlineScheduler`，`PoolScheduler` 属于 `exec::PoolScheduler`），以及 `dedup_procs_with_pool` 的 pool 参数。合并需要一个能承载两种调度器效果的行多态抽象，编译期成本高于重复的两份函数体，评估为保留。
- `lookup_type_sym` 与 `lookup_value_sym`（8 与 10 调用）：同一 `lookup_sym_filtered(c, name, bool)` 的布尔双入口。收敛方式是把 `bool` 换成 `SymFilter` 枚举，调用点总数 18 处均需加上枚举限定名，可读性下降，评估为保留。
- `type_ops.lain` 的 `type_size`、`type_align`、`struct_size`（17、10、1 调用）：作用是从 `c: Mut(Ctx)` 中取出 `ref_of(c.hir)` 再调用 `HirModule` 上的纯函数。`Ctx` 已经集中持有 `hir`，此处是唯一需要解包的位置，保留这一层访问器可以减少 28 处 `ref_of(c.hir)` 重复书写。
- `symbols.lain`、`type_caps.lain`、`type_ops.lain` 的其余谓词与投影函数：共同模式相同，保留。
- `macros.lain` 的 9 个 `*_inner`（各 1 到 4 调用）：外层 `cap_syn_*` 与 `push_synth_token` 等入口负责 `handle` 效果并打包 tape 句柄，`*_inner` 承担带效果行的实现体。效果行必须在最外层被接住，拆分由效果系统决定，保留。
- `intrinsics.lain` 的 `ty_at` 与 `hir_ref`（各 12 调用）：局部别名，替代 24 处 `HirModule::..._at(ref_of(c.hir), ...)`，保留。

## 4. 高收益清理候选 Top 10

### 4.1 第 1 位：`opt.lain` 五个零调用 `optimize_*` 壳

```mermaid
flowchart TD
  P["pipeline.lain:118 do_verify_opt"] --> MWP["optimize_module_with_policy (4 调用)"]
  P --> MWPP["optimize_module_with_policy_pool (2 调用)"]
  MWP --> OPI["optimize_procs_impl (3 调用)"]
  MWPP --> OPP["optimize_procs_on_pool (2 调用)"]
  OPI --> OPW["optimize_procs_with (4 调用)"]
  OPP --> OPW
  OPW --> OPS["optimize_proc_with_scratch (2 调用)"]
  OPS --> S["*_proc_with_scratch 六个变体"]
  X1["optimize_module_with_opts (0 调用)"] -.-> MWP
  X2["optimize_module (0 调用)"] -.-> MWP
  X3["optimize_module_with_pool (0 调用)"] -.-> MWPP
  X4["optimize_proc_with_opts (0 调用)"] -.-> OPPOL["optimize_proc_with_policy (2 调用)"]
  X5["optimize_proc (0 调用)"] -.-> OPPOL
  OPPOL -.-> OPS
  M["optimize_module_fast (2 调用)"] --> OPI
```

删除 5 个零调用壳后，`optimize_module_with_policy` 的调用点从 4 降到 2（均来自 `pipeline.lain`），`optimize_module_with_policy_pool` 从 2 降到 1，`optimize_proc_with_policy` 从 2 降到 0 并进入第二轮删除。

### 4.2 第 2 位：`opt/*.lain` 七个零调用 `*_proc` 壳

```mermaid
flowchart LR
  A["axiom_proc (0 调用)"] -.-> A2["axiom_proc_with_scratch (2 调用)"]
  G["gvn_proc (0 调用)"] -.-> G2["gvn_proc_with_scratch (2 调用)"]
  L["licm_proc (0 调用)"] -.-> L2["licm_proc_with_scratch (2 调用)"]
  M["mem2reg_proc (0 调用)"] -.-> M2["mem2reg_proc_with_scratch (2 调用)"]
  PP["propagate_proc (0 调用)"] -.-> P2["propagate_proc_with_scratch (2 调用)"]
  D["dce_proc (0 调用)"] -.-> D2["dce_proc_with_scratch (2 调用)"]
  R["renumber_proc (0 调用)"] -.-> R2["renumber_proc_with_scratch (3 调用)"]
  CORE["opt.lain 的 optimize_proc_with_scratch"] --> A2
  CORE --> G2
  CORE --> L2
  CORE --> M2
  CORE --> P2
  CORE --> D2
  CORE --> R2
```

这 7 个函数体完全同构（新建 `OptScratch`、调用 `*_with_scratch`、释放 `OptScratch`），删除后 6 个 `*_with_scratch` 的调用数各降到 1，`renumber_proc_with_scratch` 降到 2。

### 4.3 第 3 位：`check_module` 三层望远镜

```mermaid
flowchart LR
  M["macros.lain:897 expand_macro_body"] --> CM["check_module (checker.lain:1046)"]
  CM --> CMT["check_module_with_target (checker.lain:1041)"]
  CMT --> CMTA["check_module_with_target_alloc (checker.lain:1022)"]
  P["pipeline.lain:256 run_sema_stage"] --> CMTA
```

删除中间层 `check_module_with_target`，保留 `check_module` 作为 `host_os()` 默认入口，内部直接调用 `check_module_with_target_alloc(ast, text, host_os(), Allocator::system())!`。

### 4.4 第 4 位：`intrinsics.lain` 三个函数的死簇

```mermaid
flowchart LR
  U["some_u64 (0 调用)"] --> SMK["some_mk (2 调用)"]
  B["some_bool (0 调用)"] --> SMK
  SMK --> MK["mk (962 调用)"]
```

`some_u64` 与 `some_bool` 无调用者，`some_mk` 的 2 个调用点全在这两个死函数内，三个函数一起删除。

### 4.5 第 5 位：`types.lain` 的 `check_module_sig` 与 `module_matches_sig`

```mermaid
flowchart LR
  W["types.lain:895 check_witness_sig"] --> MMS["module_matches_sig (1 调用, explain=false)"]
  W --> CMS["check_module_sig (1 调用, explain=true)"]
  MMS --> CMW["check_module_sig_with (witness.lain:168, 4 调用)"]
  CMS --> CMW
  O1["witness.lain:239"] --> CMW
  O2["witness.lain:261"] --> CMW
```

两个壳在 `types.lain:905` 与 `:906` 相邻调用，共享同一 `resolve_type_raw` 回调，只差一个 `explain` 布尔量。`types.lain:906` 的返回值赋给未使用的 `let _ex`，说明该调用只取诊断副作用。内联后 `check_module_sig_with` 的调用点从 4 变为 2（均在 `witness.lain`）。

### 4.6 第 6 位：`lower` 模块入口三件套

```mermaid
flowchart LR
  M["macros.lain:906"] --> LM["lower_module (1 调用)"]
  P["pipeline.lain:214"] --> LMWP["lower_module_with_prefix (1 调用)"]
  LM --> LMC["lower_module_core (2 调用)"]
  LMWP --> LMC
```

`lower_module_with_prefix` 的 4 个实参与形参完全同名同序，删除后调用点改名为 `lower_module_core` 即可；`lower_module` 提供 3 个常量默认值，保留作为默认入口。

### 4.7 第 7 位：`pipeline.lain` 的两个驱动层薄壳

| 函数 | 调用数 | 处置 |
| --- | --- | --- |
| `run_expand_body`（`pipeline.lain:321`） | 1 | 实参原样透传给 `expand_with_macros`，删除，调用点 `pipeline.lain:328` 直连 |
| `compile_unit_to_ir`（`pipeline.lain:470`） | 0 | 为 `compile_unit_to_ir_ex` 补 `false` 与空 `dummy_pool`，整函数删除 |

### 4.8 第 8 位：`cli.lain` 与 `libcache.lain`

`read_source_file`（`cli.lain:26`）是 `fs::read_all_file(path, out)` 的纯透传，唯一调用点 `cli.lain:46`；`lib_table_has_sym`（`libcache.lain:242`）是 `lib_table_find_sym(tbl, sym).len > 0` 的 `pub` 包装，零调用。

### 4.9 第 9 位：`ctx.lain` 的零调用默认入口与错误分类别名

`new_ctx`（`ctx.lain:169`，`pub`，0 调用）为 `new_ctx_with_alloc` 补 `Allocator::system()`；`sema_err_kind`（`ctx.lain:171`）为 `enum_name` 的透传，唯一调用点在 `ctx.lain:181` 同一文件内。

### 4.10 第 10 位：三个 `enum_name` 透传壳

`lower_err_kind`（`emit.lain:22`，1 调用）、`verify_err_kind`（`verify.lain:66`，2 调用）、`trap_kind`（`trap.lain:32`，1 调用）函数体均为 `return enum_name(x);`。`lower_err_kind` 与 `trap_kind` 删除后调用点直接写 `enum_name(...)`；`verify_err_kind` 有两个调用点，保留或统一内联均可。

## 5. 完整候选表

列说明：调用数按第 2 节口径统计；转发目标列写出被委托的函数（无委托写 `-`）；建议动作取值为删除、内联、合并、保留。

### 5.1 `src/frontend/`（60）

| 函数名 | 定义位置 | 调用数 | 转发目标 | 建议动作 | 备注 |
| --- | --- | --- | --- | --- | --- |
| `push_synth_token_inner` | `expand/macros.lain:164` | 1 | - | 保留 | 带 `!{ OomErr, VmTrap }` 的实现体，外层 `push_synth_token` 负责 `handle` |
| `push_raw_str_lit_inner` | `expand/macros.lain:217` | 1 | - | 保留 | 同上，外层为 `cap_syn_raw_str_lit` |
| `push_synth_parse_inner` | `expand/macros.lain:239` | 4 | - | 保留 | 4 个 `cap_syn_*` 入口共用 |
| `syn_join_inner` | `expand/macros.lain:295` | 1 | - | 保留 | 外层 `cap_syn_join` 接效果 |
| `syn_list_join_inner` | `expand/macros.lain:349` | 1 | - | 保留 | 外层 `cap_syn_list_join` 接效果 |
| `push_fresh_ident_inner` | `expand/macros.lain:371` | 1 | - | 保留 | 外层 `cap_syn_fresh` 接效果 |
| `syn_subst_inner` | `expand/macros.lain:468` | 1 | - | 保留 | 外层 `cap_syn_subst` 接效果 |
| `syn_match_inner` | `expand/macros.lain:525` | 1 | - | 保留 | 外层 `cap_syn_match` 接效果 |
| `exec_macro_inner` | `expand/macros.lain:1355` | 1 | - | 保留 | 外层 `exec_macro` 处理宏执行效果 |
| `lower_err_kind` | `lower/emit.lain:22` | 1 | `enum_name` | 内联 | 唯一调用点 `pipeline.lain:228` |
| `expr_ty` | `lower/emit.lain:65` | 69 | `ty_of` | 保留 | 局部投影别名 |
| `local_ty` | `lower/emit.lain:66` | 10 | `ty_of` | 保留 | 局部投影别名 |
| `lower_procs_with` | `lower/emit.lain:996` | 2 | - | 保留 | 实现体 |
| `lower_procs_inline` | `lower/emit.lain:1034` | 1 | `lower_procs_with` | 内联 | 只补 `InlineScheduler`，调用点 `emit.lain:1038` |
| `lower_module_core` | `lower/emit.lain:1060` | 2 | - | 保留 | 实现体，被两个公开入口调用 |
| `lower_module` | `lower/emit.lain:1092` | 1 | `lower_module_core` | 保留 | 默认入口，补 `""`、`false`、`Option::none()` |
| `lower_module_with_prefix` | `lower/emit.lain:1094` | 1 | `lower_module_core` | 内联 | 4 个实参原样透传 |
| `ensure_fn_checked` | `sema/checker.lain:951` | 2 | - | 保留 | 实现体 |
| `check_module_with_target_alloc` | `sema/checker.lain:1022` | 2 | - | 保留 | 实现体，被 `pipeline.lain:256` 与 `check_module` 调用 |
| `check_module_with_target` | `sema/checker.lain:1041` | 1 | `check_module_with_target_alloc` | 删除 | 只补 `Allocator::system()`；`pub`，无跨模块导入 |
| `check_module` | `sema/checker.lain:1046` | 1 | `check_module_with_target` | 合并 | 保留为 `host_os()` 默认入口，改为直连 `_alloc` 变体 |
| `is_ct_int_fast` | `sema/comptime_cond.lain:7` | 3 | - | 保留 | 递归谓词实现，`_fast` 属于命名噪声 |
| `is_ct_cond_fast` | `sema/comptime_cond.lain:16` | 4 | - | 保留 | 递归谓词实现 |
| `ct_pack_field` | `sema/comptime.lain:26` | 1 | `ct_pack` | 保留 | 承担位移打包计算，唯一调用点 `comptime.lain:49` |
| `eval_hir_bool` | `sema/comptime.lain:154` | 3 | `eval_hir_u64` | 保留 | `!= 0` 语义转换 |
| `no_name` | `sema/ctx.lain:102` | 11 | `make_slice` | 保留 | 空切片常量构造 |
| `no_span` | `sema/ctx.lain:104` | 6 | `Span::empty` | 保留 | 空区间常量构造 |
| `same_hir_type` | `sema/ctx.lain:119` | 2 | `hir_key` | 保留 | `hir_key(a) == hir_key(b)` |
| `new_ctx_with_alloc` | `sema/ctx.lain:147` | 2 | - | 保留 | 实现体，构造 `Ctx` |
| `new_ctx` | `sema/ctx.lain:169` | 0 | `new_ctx_with_alloc` | 删除 | `pub`，零调用零引用 |
| `sema_err_kind` | `sema/ctx.lain:171` | 1 | `enum_name` | 内联 | 唯一调用点 `ctx.lain:181` |
| `fail_with` | `sema/ctx.lain:188` | 68 | - | 保留 | 实现体 |
| `expr_ty` | `sema/ctx.lain:220` | 69 | `HirModule::expr_at` | 保留 | `Ctx` 解包访问器 |
| `is_meta_name` | `sema/ctx.lain:248` | 1 | `eq` | 保留 | 常量谓词组合 |
| `extract_returned_expr` | `sema/ctx.lain:252` | 3 | `extract_returned_expr_with_stmts` | 保留 | 抛弃行号输出的三调用入口 |
| `simd_u8x16_ty` | `sema/intrinsics.lain:25` | 2 | `intern` | 保留 | 常量类型构造器 |
| `slice_of_impl` | `sema/intrinsics.lain:49` | 1 | - | 保留 | 实现体 |
| `source_dir_impl` | `sema/intrinsics.lain:83` | 1 | - | 保留 | 实现体 |
| `ty_at` | `sema/intrinsics.lain:108` | 12 | `HirModule::type_at` | 保留 | `Ctx` 解包访问器 |
| `hir_ref` | `sema/intrinsics.lain:109` | 12 | `ref_of` | 保留 | `Ctx` 解包访问器 |
| `some_mk` | `sema/intrinsics.lain:110` | 2 | `Option(HirExprId)::some` | 删除 | 两个调用点均为死函数，随死簇删除 |
| `some_u64` | `sema/intrinsics.lain:113` | 0 | `some_mk` | 删除 | 零调用零引用 |
| `some_bool` | `sema/intrinsics.lain:116` | 0 | `some_mk` | 删除 | 零调用零引用 |
| `stmt_expr_id` | `sema/stmt_check.lain:125` | 2 | `HirModule::add_stmt` | 保留 | 构造 `HirStmt::Expr` |
| `stmt_let_id` | `sema/stmt_check.lain:127` | 2 | `HirModule::add_stmt` | 保留 | 构造 `HirStmt::Let` |
| `lookup_type_sym` | `sema/symbols.lain:87` | 8 | `lookup_sym_filtered` | 合并 | 布尔双入口之一，可由 `SymFilter` 枚举收敛，收益低 |
| `lookup_value_sym` | `sema/symbols.lain:89` | 10 | `lookup_sym_filtered` | 合并 | 同上 |
| `struct_size` | `sema/type_ops.lain:52` | 1 | `HirModule::struct_at` | 保留 | 取 `.size`；可选内联到 `types.lain:775` |
| `type_size` | `sema/type_ops.lain:54` | 17 | `HirModule::type_size` | 保留 | `Ctx` 解包访问器 |
| `type_align` | `sema/type_ops.lain:55` | 10 | `HirModule::type_align` | 保留 | `Ctx` 解包访问器 |
| `instantiate_effect_call_core` | `sema/types.lain:113` | 2 | - | 保留 | 实现体 |
| `declare_fn_core` | `sema/types.lain:1143` | 1 | - | 保留 | 实现体，`_core` 仅为命名 |
| `declare_context_common` | `sema/types.lain:1173` | 1 | - | 保留 | 实现体，`_common` 仅为命名 |
| `declare_extern_common` | `sema/types.lain:1216` | 1 | - | 保留 | 实现体，`_common` 仅为命名 |
| `path_tail_name` | `sema/types.lain:1719` | 4 | `Span::slice` | 保留 | 索引计算加切片 |
| `resolve_type_raw` | `sema/types.lain:1785` | 0 | - | 保留 | 0 直接调用，3 处函数值引用（`types.lain:1807`、`:1818`、`:1865`） |
| `check_module_sig` | `sema/types.lain:1798` | 1 | `check_module_sig_with` | 内联 | 只补 `explain` 与 `resolve_type_raw` |
| `module_matches_sig` | `sema/types.lain:1810` | 1 | `check_module_sig_with` | 内联 | 只补 `false` 与 `resolve_type_raw` |
| `check_module_sig_with` | `sema/witness.lain:168` | 4 | - | 保留 | 实现体 |
| `two_char_op` | `syntax/reader.lain:13` | 1 | `if` | 保留 | 常量映射表，唯一调用点 `reader.lain:96` |

### 5.2 `src/backend/`（8）

| 函数名 | 定义位置 | 调用数 | 转发目标 | 建议动作 | 备注 |
| --- | --- | --- | --- | --- | --- |
| `emit_c_ty_impl` | `c99.lain:65` | 2 | - | 保留 | 实现体，由 `emit_c_ty` 与 `emit_extern_c_ty` 以 `is_ext` 常量分派 |
| `is_stdlib_wrapped_extern` | `c99.lain:92` | 3 | `str::eq` | 保留 | 常量谓词组合 |
| `is_stdio_extern` | `c99.lain:95` | 2 | `is_stdio_wrapped_extern` | 保留 | 常量谓词组合 |
| `is_argv_extern` | `c99.lain:98` | 2 | `str::eq` | 保留 | 常量谓词组合 |
| `is_c_wrapped_extern` | `c99.lain:245` | 1 | `is_stdio_wrapped_extern` | 保留 | 双谓词组合，唯一调用点 `c99.lain:515` |
| `is_wasm_alloc_extern` | `c99.lain:248` | 1 | `str::eq` | 保留 | 常量谓词组合，被 `is_preamble_extern` 调用 |
| `is_preamble_extern` | `c99.lain:251` | 2 | `is_stdio_extern` | 保留 | 五谓词组合 |
| `is_atomic_ext` | `x64.lain:61` | 1 | - | 保留 | 常量谓词组合，唯一调用点 `x64.lain:876` |

### 5.3 `src/driver/`（9）

| 函数名 | 定义位置 | 调用数 | 转发目标 | 建议动作 | 备注 |
| --- | --- | --- | --- | --- | --- |
| `read_source_file` | `cli.lain:26` | 1 | `fs::read_all_file` | 内联 | 2 个实参原样透传，调用点 `cli.lain:46` |
| `run_file_inner` | `cli.lain:43` | 1 | - | 保留 | 实现体，`_inner` 仅为命名，唯一调用点 `cli.lain:348` |
| `lib_table_has_sym` | `libcache.lain:242` | 0 | `lib_table_find_sym` | 删除 | `pub`，零调用零引用 |
| `select_opt_policy` | `pipeline.lain:101` | 1 | - | 保留 | 读取 `cli::has` 环境实现 |
| `run_expand_body` | `pipeline.lain:321` | 1 | `expand_with_macros` | 内联 | 4 个实参原样透传，调用点 `pipeline.lain:328` |
| `compile_unit_to_ir_ex` | `pipeline.lain:350` | 2 | - | 保留 | 实现体 |
| `compile_unit_to_ir` | `pipeline.lain:470` | 0 | `compile_unit_to_ir_ex` | 删除 | 私有包装，补 `false` 与空 `dummy_pool` |
| `compile_to_ir_ex` | `pipeline.lain:480` | 2 | - | 保留 | 实现体，含 `loader` 打包 |
| `emit_c99_with_target` | `pipeline.lain:504` | 2 | - | 保留 | 实现体 |

### 5.4 `src/kernel/`（26）

| 函数名 | 定义位置 | 调用数 | 转发目标 | 建议动作 | 备注 |
| --- | --- | --- | --- | --- | --- |
| `decode_lir` | `ir/codec.lain:353` | 0 | `decode_lir_with_entry` | 删除 | `pub`，零调用零引用 |
| `is_mangled_export` | `ir/model.lain:158` | 7 | `str::starts_with` | 保留 | 前缀谓词，7 处跨模块调用 |
| `policy_fast` | `ir/opt.lain:28` | 2 | - | 保留 | 常量策略构造器 |
| `optimize_proc_with_policy` | `ir/opt.lain:70` | 2 | - | 保留 | 管理 `OptScratch` 生命周期；删除两个壳后调用数归零，进入第二轮删除 |
| `optimize_proc_with_opts` | `ir/opt.lain:76` | 0 | `optimize_proc_with_policy` | 删除 | `pub {}` 块成员，零调用零引用 |
| `optimize_proc` | `ir/opt.lain:80` | 0 | `optimize_proc_with_policy` | 删除 | `pub {}` 块成员，零调用零引用 |
| `optimize_procs_with` | `ir/opt.lain:84` | 4 | - | 保留 | 实现体 |
| `optimize_procs_impl` | `ir/opt.lain:120` | 3 | - | 保留 | 实现体 |
| `optimize_procs_on_pool` | `ir/opt.lain:131` | 2 | - | 保留 | 实现体 |
| `optimize_module_with_policy` | `ir/opt.lain:141` | 4 | - | 合并 | 与 `_pool` 变体同构，差异为调度效果行类型；删除两个零调用壳后降至 2 调用 |
| `optimize_module_with_policy_pool` | `ir/opt.lain:170` | 2 | - | 合并 | 同上；删除 `optimize_module_with_pool` 后降至 1 调用 |
| `optimize_module_with_opts` | `ir/opt.lain:198` | 0 | `optimize_module_with_policy` | 删除 | `pub {}` 块成员，零调用零引用 |
| `optimize_module_with_pool` | `ir/opt.lain:202` | 0 | `optimize_module_with_policy_pool` | 删除 | `pub {}` 块成员，零调用零引用 |
| `optimize_module_fast` | `ir/opt.lain:206` | 2 | `optimize_procs_impl` | 保留 | 被 `macros.lain:924` 与 `comptime.lain:96` 调用 |
| `optimize_module` | `ir/opt.lain:210` | 0 | `optimize_module_with_policy` | 删除 | `pub {}` 块成员，零调用零引用 |
| `axiom_proc` | `ir/opt/axiom.lain:194` | 0 | `axiom_proc_with_scratch` | 删除 | `pub`，零调用零引用 |
| `gvn_proc` | `ir/opt/gvn.lain:173` | 0 | `gvn_proc_with_scratch` | 删除 | `pub`，零调用零引用 |
| `licm_proc` | `ir/opt/licm.lain:158` | 0 | `licm_proc_with_scratch` | 删除 | `pub`，零调用零引用 |
| `mem2reg_proc` | `ir/opt/mem2reg.lain:406` | 0 | `mem2reg_proc_with_scratch` | 删除 | `pub`，零调用零引用 |
| `propagate_proc` | `ir/opt/prop.lain:222` | 0 | `propagate_proc_with_scratch` | 删除 | `pub`，零调用零引用 |
| `dce_proc` | `ir/opt/prop.lain:302` | 0 | `dce_proc_with_scratch` | 删除 | `pub`，零调用零引用 |
| `renumber_proc` | `ir/opt/prop.lain:382` | 0 | `renumber_proc_with_scratch` | 删除 | `pub`，零调用零引用 |
| `dedup_procs_with_pool` | `ir/opt/reach.lain:231` | 4 | - | 保留 | 实现体 |
| `verify_err_kind` | `ir/verify.lain:66` | 2 | `enum_name` | 保留 | 也可内联，两处调用点 |
| `verify_module_with_pool` | `ir/verify.lain:282` | 1 | - | 保留 | 实现体，唯一调用点 `pipeline.lain:114` |
| `trap_kind` | `vm/trap.lain:32` | 1 | `enum_name` | 内联 | 唯一调用点 `trap.lain:37` |

## 6. 对外 API 约定与本轮只读声明

可安全删除的 19 个函数中，有 15 个声明为 `pub` 或位于 `pub {}` 块：`new_ctx`、`lib_table_has_sym`、`decode_lir`、`optimize_proc_with_opts`、`optimize_proc`、`optimize_module_with_opts`、`optimize_module_with_pool`、`optimize_module`、`axiom_proc`、`gvn_proc`、`licm_proc`、`mem2reg_proc`、`propagate_proc`、`dce_proc`、`renumber_proc`。逐个核对全仓 `use import(...)` 语句，这些名字均未出现在任何导入清单内：

- `kernel::ir::opt` 的导入清单为 `OptPolicy`、`policy_fast`、`policy_vm`、`policy_full`、`optimize_module_with_policy`、`optimize_module_with_policy_pool`、`optimize_module_fast`。
- `kernel::ir::codec` 通过模块别名 `codec` 使用，仅调用 `codec::encode_lir`（`pipeline.lain:584`）。
- `driver::libcache` 通过模块别名使用 `lib_table_new`、`lib_table_deinit`、`load_lmeta_file`、`lib_table_find_sym`。

`src/` 下的 `pub` 属于编译器内部模块导出，`std/` 才是对外发布的库，本轮零调用候选中没有 `std/` 成员，因此删除动作不触及对外 API 约定。

本轮的只读约束遵守情况：全程只创建了 `docs/07-wrapper-audit-report.md`，所有 `.lain` 文件保持未修改状态，未执行 `build_runner.exe` 与任何编译、测试命令。
