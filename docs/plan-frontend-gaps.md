# 新前端缺失语言特性：实施方案与效应句柄接口

适用范围：`frontend/` 新前端（`driver/` + `frontend/` + `kernel/` 这条链路），以及它降低效应时使用的运行时接口。文中每条现状都给出文件与行号，便于核对。

## 1. 现状与验收口径

### 1.1 四种语法缺口

新前端目前能编译的范围是 `driver/cli.lain` 递归导入的 50 个文件。仓库里其余源码卡在四种语法上：

- **带归纳变量的循环**：`frontend/ast/parser.lain:1109` 的 `parse_loop_stmt` 把标签、参数列表全部丢弃，只生成 `while true`；`break`/`continue`（`frontend/ast/parser.lain:1017-1045`）丢弃标签。使用者 13 个文件，其中 `test.lain:480`、`std/build.lain:34`、`std/json.lain`、`std/coro.lain`、`std/meta/reflect.lain`、`examples/overhaul_showcase.lain`、`tools/lain_lsp.lain` 在主链上。
- **编译期展开**：`frontend/ast/model.lain:281` 的 `Decl` 只有 `Let`/`PubBlock`/`Use`/`Extern`/`ComptimeIf`，没有 `ComptimeFor`；`fields_of`、`f.name`/`f.offset`/`f.type`、成员切片 `v.[:name]` 都不存在。使用者 8 个文件，`test.lain:666,680,692` 与 `examples/comptime_soa.lain` 在主链上。
- **模块可见性**：`frontend/ast/model.lain:261` 的 `UseDecl { target, names }` 要求 `use 路径::{ ... }`，裸 `use M;` 在 `frontend/ast/parser.lain:1871` 直接 `fail_tok`；`open M;` 完全不存在。使用者 23 个文件。
- **效应实例化与 `resume`**：`effect { ... }` 只能出现在声明位置（`frontend/ast/parser.lain:713`），sema 里没有 `HirType::Effect`；效应行存的是名字字符串（`frontend/sema/types.lain:129` 的 `fn_eff_names: Vec(Slice(u8))`），因此 `!{ LangError(LangDbError) }` 这类参数化效应无法表示；`resume` 在新前端没有任何实现。

### 1.2 验收口径

六条全部满足才算完成：

1. `./build/lainc_v2 --test` 28 项全部通过。
2. 新前端编译 `test.lain` 得到 C，clang 编译后运行输出 `ALL SUITES PASSED`（13 套件 289 断言）。
3. 新前端编译 `build.lain`，产物跑 `--bootstrap` 通过（`stage2.l1 == stage3.l1`）。
4. `driver/cli.lain` 的 `--c99` 输出在 v3/v4 之间保持逐字节固定点。
5. `examples/{overhaul_showcase,comptime_soa,concepts_monoid,modular_telemetry_engine}.lain` 编译通过。
6. `frontend/` 里新增的代码继续能被 `bootstrap/lainc_boot.c` 编译通过。

第 6 条附带旧编译器的三条既有约束（`AGENTS.md` 的 Legacy bootstrap compiler constraints 已记录）：

- `and`/`or` 不短路，可能读空容器的调用必须放进独立的 `if` 块。
- 与枚举或结构体字面量比较的条件必须加括号。
- 非 `Copy` 聚合从 `deref` 字段赋给局部变量是移动（源字段被清零），不要写这种形态。

## 2. 循环：带归纳变量的 `loop` 与循环表达式

### 2.1 语法

    loop 标签? ( 名: 类型 = 初值, ... )? while 条件? { 体 }

- 无参数、无条件：`loop { ... }`，无限循环，结果类型 `Void`。
- 有参数：每个归纳变量在进入循环前求值一次，成为循环作用域里的可变绑定。
- 有条件：条件在每个轮次的体之前求值，必须为 `bool`。
- 循环是表达式，结果类型等于**最后一个**归纳变量的类型；没有归纳变量时结果类型是 `Void`。
- `break 标签?(值)?` 结束最内层或指定标签的循环，并把值作为循环结果。
- `continue 标签?(实参...)` 写回归纳变量后进入下一轮；不带实参时归纳变量保持当前值。

语言里另有 `while 条件 { 体 }`（`frontend/ast/parser.lain:1098`），两种语句并存：`while` 没有参数与结果值，`loop` 有。

### 2.2 AST

新增：

    let LoopParam = struct { name: Span, ty: ExprId, init: ExprId };
    let LoopExpr = struct { label: Option(Span), params: IdRange, cond: Option(ExprId), body: ExprId, span: Span };
    let BreakStmt = struct { label: Option(Span), val: Option(ExprId) };
    let ContinueStmt = struct { label: Option(Span), args: IdRange };

`Expr` 增加 `Loop(LoopExpr)`；`Stmt` 的 `Break`/`Continue` 改为携带上面两个结构；`Module` 增加 `loop_params: LoopParamVec`（与现有 `params`/`witnesses` 同样的做法）。

### 2.3 解析

`frontend/ast/parser.lain`：

- 新增 `parse_loop_expr`，在 primary 位置识别 `loop`；删掉 `parse_loop_stmt`，语句位置的循环统一走表达式语句。
- `break`/`continue` 分支接受可选标签与括号组；`continue` 的括号组内容进 `args`，`break` 的括号组最多一项，进 `val`。

### 2.4 语义

HIR 增加：

    let HirLoop = struct { params: HirRange, inits: HirRange, cond: Option(HirExprId), body: HirExprId, result_ty: TypeId, span: Span };
    let HirExprKind = enum { ..., Loop(HirLoop) };

- 归纳变量建为可变的 `HirLocal`，初值按参数类型检查；体的作用域里可见这些局部变量（可赋值）。`params` 与 `inits` 是并行区间：前者指向 `HirModule.loop_locals`，后者指向表达式表。
- 结果类型：有参数取最后一个参数的类型，无参数取 `Void`。
- `Ctx` 增加 `loop_param_tys: Vec(TypeId)` 与 `loop_stack: Vec(LoopKind)`，元素 `LoopKind { label: Option(Span), result_ty: TypeId, param_start: u32, param_len: u32 }`（`param_start`/`param_len` 指向 `loop_param_tys` 的一个窗口）；进入循环体时压入，离开弹出。`while` 同样压入一项，`param_len` 为 0。
- `break`：结果类型非 `Void` 时必须带值且类型匹配；结果类型为 `Void` 时不能带值；找不到标签报新的 `SemaErr::BadLoopBreak(Span)`。
- `continue`：实参数量与类型按位置匹配 `loop_param_tys` 里的窗口；无实参时保持当前值。

### 2.5 降低

`ctx.loops` 由 `LoopVec`（元素 `LoopToken`）改为 `LoopEntryVec`，元素：

    let LoopEntry = struct { tok: LoopToken, result_ty: Ty, params: HirRange };

`lower_loop` 的步骤：

1. 为每个归纳变量 `alloca` 一个槽，并按类型把 `inits` 里对应表达式的值写进槽；槽地址留在 `slots`，`inits` 的降低与写入全部在 `begin_loop` 之前完成。
2. `let tok = ctx.pb.begin_loop(res_ty)`，`res_ty` 是循环结果类型对应的 `Ty`。
3. 压入 `LoopEntry`。
4. 有条件时：降低条件，与 0 比较取反，在 `begin_if`/`end_if` 内 `emit_break(tok, 最后一个槽的值)`；结果类型为 `Void` 时 `emit_break(tok, none_val())`。
5. 降低体；随后 `emit_continue(tok)`。
6. 弹出 `LoopEntry`，`let lv = ctx.pb.end_loop(tok)`，返回 `parse_val(lv)`。

`break`/`continue` 的降低：按标签从 `ctx.loops` 末尾向前查找，无标签取最后一项；`break` 用 `emit_break(entry.tok, val)`，`continue` 按位置从 `entry.params` 取槽并写入实参，再 `emit_continue(entry.tok)`。实参缺省时槽保持当前值。

IR 不需要新操作码：`kernel/ir/builder.lain:171` 的 `begin_loop(res_ty)` 在结果类型非 `Void` 时分配结果值，`kernel/ir/builder.lain:180` 的 `end_loop` 返回它；`kernel/ir/builder.lain:232` 的 `emit_break(tok, val)` 携带值；C 后端 `kernel/backend/c99.lain:380` 与 VM `kernel/vm/engine.lain:370` 都已经把 `break` 的值写进循环结果槽。规格见 `docs/01-lain-ir.md:179-215`。

`frontend/lower/emit.lain:493` 的 `loop_entry_of` 按深度定位 `LoopEntry`；`:503` 的 `lower_break` 与 `:520` 的 `lower_continue` 消耗 `HirBreak`/`HirContinue`，把值或实参写进对应槽再发 `Op::Break`/`Op::Continue`。

## 3. 编译期展开：`comptime for`、`fields_of`、成员切片、`open`

### 3.1 语法

    comptime for 名 in 序列 { ... }
    open 路径;
    v.[: 表达式 ]

序列只有两种形态，与旧实现一致：整型区间 `a..b`（上界不含）与 `fields_of(T)`（按结构体字段迭代）。

### 3.2 AST

- `ComptimeFor { var_name: Span, seq: ExprId, body: IdRange, span: Span }`，同时作为 `Decl` 与 `Stmt` 的成员（模块级与函数体都要）。
- `open` 作为 `Decl::Use` 的变体：`UseDecl` 增加 `is_open: bool`。
- postfix 增加 `.[: 表达式 ]` → `SpliceExpr { base: ExprId, name: ExprId }`。

### 3.3 语义

- 新增 `fields_of_intrinsic`，与 `frontend/sema/types.lain:3936` 的 `size_of_intrinsic` 同形：先 `resolve_type`，再 `ensure_struct_laid_out`，返回结构体的字段数。只允许在函数体与 `comptime for` 内出现；`flatten_decls`/`flatten_mod_decls` 阶段遇到报 `SemaErr::Unsupported(Span)`（`frontend/sema/hir.lain:39-50`）。
- `Ctx` 增加 `ct_scopes: Vec(CtScope)`，`CtSeq = enum { Range { from: u64, to: u64 }, Fields { struct_idx: u32, count: u32 } }`。
- 每个轮次把循环变量绑定成 `CtBind = enum { Int(u64), Field { name: Slice(u8), offset: u64, size: u64, ty: TypeId } }`，体的语句序列按块重新检查一遍；体里 `term` 置位（遇到 `return`/`break`/`continue` 触发）则停止展开。
- `f.name` 折叠为字符串字面量，`f.offset`/`f.size` 折叠为 `u64` 常量，`f.type` 折叠为类型值，从而 `size_of(f.type)` 能在 `size_of_intrinsic` 里直接求值。
- `v.[: 表达式 ]`：表达式求值成字段名后，按 `base` 的类型查字段，生成 `HirExprKind::Field`。
- `open M;` 在 `frontend/sema/types.lain:5907` 的 `apply_uses_and_aliases` 里把模块的全部 `pub` 成员登记进当前模块。

## 4. 模块可见性：裸 `use` 与隐式 witness

### 4.1 现状

`frontend/sema/types.lain:2759` 与 `:5907` 处理 `UseDecl` 时遍历 `names`，空 `names` 自然变成空循环，因此 `use M;` 目前等于没有效果。`frontend/sema/types.lain:4155` 的 `build_generic_fn` 只支持 witness 的显式实参与 `default_expr`（`:4212-4234`），没有隐式候选搜索；UFCS 方法查找（`frontend/sema/types.lain:4998-5090`）扫描全部 `deref(c).modules`，没有作用域概念，也没有歧义诊断。

### 4.2 设计

- `use 路径;` 解析成 `UseDecl { target, names: 空 }`。sema 里 `names.len == 0` 时登记激活，不做名字导入。
- `Ctx` 增加 `active_mods: Vec(ActiveMod)`，`ActiveMod { mi: u32, depth: u32 }`；`depth` 是作用域深度，进入块时登记、离开块时按 `depth` 回收。
- UFCS 候选集合由「全部模块」改为「当前模块自己声明的模块 + 当前作用域链上被 `use` 激活的模块」，按 `depth` 由内到外查找；同一层多于一个命中时报歧义（新的 `SemaErr::AmbiguousMethod(Span)`）。
- witness 缺省顺序：显式实参 → 签名里的 `default_expr` → 激活集合里 `self_tid` 与接收者类型匹配且成员齐全的模块；都找不到时报「缺少 witness」并给出位置。
- `open M;` 与裸 `use M;` 的区别：`open` 导入短名，`use` 只登记激活。

## 5. 效应实例化

### 5.1 现状

`frontend/ast/parser.lain:713` 只在声明位置解析 `effect`，`frontend/ast/model.lain:183` 的 `EffectOp` 已有 `name`/`params`/`ret_ty`/`span`；`PerformExpr`（`:160`）用 `eff: Option(ExprId)` 携带效应来源。sema 里没有 `HirType::Effect`，效应行是名字字符串（`frontend/sema/types.lain:129`），参数化效应无法表示。

### 5.2 设计

- `HirType` 增加 `Effect { inst: u32 }`；`Effect` 作为内建类型名注册（与 `frontend/sema/types.lain:487` 的 `sig_tid` 同样做法）。
- `effect { ... }` 可以作为表达式求值，结果是一个编译期效应值（`HirType::Effect`）。
- `Ctx` 增加 `eff_insts: Vec(EffInst)`，`EffInst { source: EffSource, args: Vec(TypeId), ops: HirRange }`，`EffSource = enum { Decl(DeclId), Expr(ExprId) }`；按 `(source, args)` 规范化去重，因此 `LangError(LangDbError)` 与 `LangError(LangIoErr)` 是两个实例。
- 效应行条目的类型实参来自对效应函数的编译期调用求值，例如 `LangError(LangDbError)` 先解析成函数、再把实参类型求出来。
- `fn_eff_names: Vec(Slice(u8))` 改为 `fn_effs: Vec(u32)`，写入在 `frontend/sema/types.lain:203-213`，读取在 `:1017`、`:1073`、`:4603`、`:5040`。`eff_allowed` 的三条来源（外层 `handle` 分支覆盖集合、当前函数 `!{ ... }` 集合、特殊效应 `Trap`）不变，比较对象换成实例 id。
- 返回类型为 `Never` 的操作：`perform` 之后控制流终止（`HirExprKind::Perform` 的检查结果标记为 `diverged`），分支体里禁止 `resume`。

## 6. 效应句柄接口：CPS 与 Fiber

`frontend/lower/eff_lower.lain` 现在是 26 行占位（只定义 `EffPlan`），重写为接口层；`frontend/lower/emit.lain` 现有的 `Handle`/`Perform`/`Propagate` 分支改为调用接口，具体的句柄种类各有一份实现。

### 6.1 种类与配置

    let HandlerKind = enum { Cps, Fiber };

    let HandlerSpec = struct {
      kind: HandlerKind,
      eff_idx: u32,
      tags: Vec(u64),
      dispatch: ProcId,
      captures: Vec(HirLocalId),
      fiber_bytes: u64,
    };

`tags` 是本句柄认领的标签集合，标签编码沿用 `(eff_idx << 32) + (op_idx + 1)`。

### 6.2 钩子

两个实现各自提供，`lower_expr` 只调钩子：

- `push_handler(ctx, spec) -> ValId`：压帧，返回保存旧帧链顶层地址的槽。
- `pop_handler(ctx, slot)`：恢复帧链顶层地址。
- `lower_perform(ctx, p) -> EmitOut`
- `lower_resume(ctx, r) -> EmitOut`
- `lower_handle(ctx, h) -> EmitOut`

### 6.3 帧记录

帧记录布局与句柄种类无关，捕获槽在尾部：

- `+0` `kind`：0 = Cps，1 = Fiber。
- `+8` `dispatch`：统一签名 `(tag: u64, payload: Addr, frame: Addr, out: Addr) -> u64`，`frame` 是帧自身地址。
- `+16` `env`：保留，当前写 0。
- `+24` `prev`：上一层帧记录的地址。
- `+32 + 8*i`：第 i 个捕获槽的地址（分支体读写外层局部变量时用）。
- `+32 + 8*捕获数`：实现私有字段（Fiber 用该处存放 continuation）。

帧记录分配在 `handle` 所在的函数帧里（`alloca`），因此它的生存期与句柄主体一致。

### 6.4 状态字

`dispatch` 的返回值三个值：

- `0` 不认领：`perform` 站点沿 `prev` 继续查找。
- `1` 已恢复：`out` 里是本次操作的值，`perform` 站点按操作返回类型读取后继续执行。
- `2` 已中止：`out` 里是 `handle` 的结果值，`perform` 站点必须把控制交回 `handle` 站点。

### 6.5 全局数据

三块数据，由 `add_eff_data` 一次性建立（现在的 `frontend/lower/emit.lain` 已有 `_eff_state`）：

- `_eff_top`：8 字节，帧链顶层地址，初始为 0。
- `_eff_state`：32 字节，`+0` 种类（0 空闲，1 未认领，2 中止结果待取），`+8` 认领帧地址，`+16` 与 `+24` 保留。
- `_eff_payload`：128 字节，载荷或中止结果的值缓冲。

`_eff_state` 只承担「没有帧认领」与「中止结果待取」两种跨过程传递；帧链就地解决的情形不写它。认领帧地址让跳过帧链的 `Perform` 站点知道该跳出哪个逃逸循环。载荷超过 128 字节的操作由 lower 报 `EffectPayloadTooLarge`。

### 6.6 `perform` 站点（与种类无关）

1. 把操作参数按 8 字节步长打包进 `_eff_payload`，得到载荷地址；本过程再开 128 字节临时缓冲 `out`。
2. `let cur = load(_eff_top)`；循环：`cur` 非 0 时 `st = call_indirect(load(cur + 8), [tag, payload_addr, cur, out_addr])`。
3. `st == 2`：记下「本帧就是认领者」，跳出循环。
4. `st == 1`：按操作返回类型从 `out` 读取，作为 `perform` 表达式的值继续。
5. `st == 0`：若 `_eff_state` 种类非 0（处理器分支内部已经中止，不能把同一分支再执行一次），记下「已中止」与 `load(_eff_state + 8)` 的认领帧地址，跳出循环；否则 `cur = load(cur + 24)`，继续循环。
6. 循环结束且 `st != 1`：把认领帧地址写进 `_eff_state + 8`；`st == 2` 时把 `out` 的 128 字节复制进 `_eff_payload` 并把种类写 2，`st == 0` 时把种类写 1；然后 `emit_abandon_to(ctx, 认领帧地址)`。
7. 帧链走空（`cur == 0`）：种类写 1，认领帧地址写 0，由 `emit_abandon_to` 逐层外抛，最终 `trap`。`Never` 操作直接走这条路径。

`emit_abandon_to` 与 `emit_eff_check` 沿用现有实现：`esc_frames` 里找到认领帧所属的逃逸循环就 `emit_break` 过去，找不到则 `emit_proc_return_junk`；`emit_eff_check` 在 `_eff_state` 种类非 0 时同样跳到 `load(_eff_state + 8)` 对应的逃逸循环。

`handle` 站点的逃逸循环结束后：种类 2 则从 `_eff_payload` 读结果、清 `_eff_state`，作为 `handle` 的值；种类 1 表示中止发生在没有认领者的路径上（处理器分支内部再抛出的未处理效应），`_eff_state` 保持原值继续向外传播，直到进程入口转成 `trap`。`handle` 站点在降低主体之前把 `_eff_state` 清零、把帧挂到 `_eff_top` 并保存旧值到帧的 `+24`，主体结束后恢复 `_eff_top`，因此分支体里的 `perform` 看到的是外层帧。

### 6.7 CPS 实现

文件 `frontend/lower/eff_cps.lain`。

- `push_handler`：本过程 `alloca(8, 4 + 捕获数 + 1)`，写入 `kind = 0`、句柄过程地址（`SymAddr`，`aux = 1`，对应 `kernel/backend/c99.lain:222` 的 `p_<n>`）、帧自身地址、上一层 `_eff_top`、捕获槽地址表；然后 `_eff_top = 记录地址`，返回保存旧值的槽。
- `dispatch` 就是句柄过程本体：`switch tag` 命中后，按操作参数类型从 `payload` 指针加载绑定变量，降低分支体。分支体里：
  - `resume(e)` 降低成「把 `e` 按操作返回类型存进 `out` 指针 + 返回 1」，控制流在此终止。
  - 不含 `resume` 的分支体（中止型分支）：分支体的值按 `handle` 结果类型存进 `out` + 返回 2。
  - `default` 返回 0。
- `lower_resume`：sema 已保证 `resume` 在尾部位置且每条路径一次，因此降低结果就是上面那条「写 `out` + 返回 1」。分支体里 `resume` 之后的语句不可达。
- `pop_handler`：正常结束时恢复 `_eff_top`。被中止型 `perform` 打断时先恢复 `_eff_top`，再执行 `handle` 站点后续逻辑，这样分支体里再发生的 `perform` 看到的是外层帧。

语义：`perform` 的续体就是 `perform` 站点之后的部分，恢复即在站点继续，因此 `resume` 只能出现在尾部位置。仓库里需要 `resume` 的用例（`test.lain:227-298` 六处、`tests/meta/effect_resumable.lain`、`tests/ir_verify_test.lain`）全部是尾部形态。

### 6.8 Fiber 实现

文件 `frontend/lower/eff_fiber.lain`。每个 `handle` 用两个 fiber：主体 fiber 运行 `handle` 的主体，句柄 fiber 运行分支体。

- `handle` 站点：`lain_fiber_new(body_entry, fiber_bytes)`、`lain_fiber_new(dispatch_entry, fiber_bytes)`，压帧（`kind = 1`、`dispatch = dispatch_entry`、私有字段 `continuation` 初始为 0），然后 `lain_fiber_switch(body_fiber, 帧地址)`。主体结束时 `body_entry` 把结果写进帧的 `out` 并切回 `handle` 站点；中止型分支结束时句柄 fiber 直接把 `handle` 结果写进 `out` 并切回。因此 `handle` 站点只有一次 `switch`，结果永远从 `out` 取。
- `perform` 站点遇到 `kind == 1` 的帧：把 offer（标签、载荷指针、`out` 指针）放进帧的私有字段；若 `continuation` 为 0（首次）则记下当前 fiber，然后 `lain_fiber_switch(dispatch_fiber, 帧地址)`；返回后按状态字 1/2 处理，0 表示该帧不认领，继续沿 `prev`。
- `dispatch_entry` 是一个循环：取一次 offer，按标签选中分支体并降低它；分支体结束时把值写进 `out`、置状态字（恢复 1、中止 2）并切回 `continuation`；没有匹配标签则返回 0。
- 分支体里的 `resume(e)`：`lain_fiber_switch(continuation, e)`。这次切换把值送回 `perform` 站点，被恢复的计算继续执行：
  - 该计算正常结束：值作为 `resume` 的返回值，类型是 `handle` 的结果类型，分支体在 `resume` 之后可以继续写代码。
  - 该计算再次 `perform`：控制回到句柄 fiber 里 `resume` 这个切换点，返回一个新 offer。因此 `resume` 的降低形态是「切换 + 分派循环」：拿到 offer 后就地压低一次分支体，再切换，直到拿到完成值。这个循环与 `dispatch_entry` 是同一段代码，实现上生成为一个过程 `dispatch_loop(帧地址, 已完成标志)`，`dispatch_entry` 用「已完成 = 0」进入，`resume` 用「已完成 = 1」进入。
  - 因此同一 continuation 被再次恢复需要多重要恢复能力：后端提供 `lain_fiber_copy` 时支持，缺少时 sema 在编译期报 one-shot 违例。
- `lain_fiber_free` 在两个 fiber 都结束、帧弹出后调用。

### 6.9 运行时原语

IR 只看到 `declare_extern` 的保留链接名，两个后端各实现一份：

- `lain_fiber_new(entry: u64, fiber_bytes: u64) -> u64`
- `lain_fiber_switch(fiber: u64, arg: u64) -> u64`
- `lain_fiber_free(fiber: u64) -> u64`
- `lain_fiber_copy(fiber: u64) -> u64`（不支持时返回 0）

C 后端：写在 `kernel/backend/c99.lain` 就地生成的内联头里（`lain_udiv` 附近，`:70`）。Windows 用 `CreateFiber`/`SwitchToFiber`/`DeleteFiber`，POSIX 用 `ucontext` 或自带的内存切换。

VM 后端：`kernel/vm/sched.lain` 注册同名 cap，任务的内存区见 `kernel/vm/tcb.lain`，`lain_fiber_copy` 复制该内存区。

### 6.10 语法与 sema 规则

- `handle 表达式 with { ... }` 是 CPS（默认）；`handle 表达式 with fiber { ... }` 是 Fiber。`HandleExpr` 增加 `kind: HandlerKind`，解析器在 `with` 后识别 `fiber` 关键字。
- `resume` 是表达式 `ResumeExpr { op_value: ExprId }`，只在 `handle` 的分支体内合法；其他位置报 `SemaErr::Unsupported(Span)` 并带源码定位。
- `resume` 的值类型必须等于操作声明的返回类型。
- 返回类型为 `Never` 的操作禁止出现在带 `resume` 的分支里。
- CPS：`resume` 必须在尾部位置（整个分支体，或 `if`/`match` 各分支的尾部，递归判定），每条路径恰好一次。
- Fiber：位置不限；多次恢复依赖 `lain_fiber_copy`，声明不支持时报 one-shot 违例。
- `HirHandleArm` 增加 `has_resume`/`tail_resume`/`resume_count`；`HirHandle` 增加 `kind`。
- 分支体引用的外层局部变量由 HIR 遍历收集成 `captures`，两种实现按同一个捕获表访问，因此分支体可以读写外层局部变量（旧实现只支持不捕获外层变量的分支体）。

### 6.11 扩展点

新增第三种句柄种类只需要三件事：实现五个钩子、在 `HandlerSpec` 里带上自己需要的字段、让运行时提供对应原语。`perform` 站点、状态字、帧记录头部、`emit_abandon_to`/`emit_eff_check`、sema 的分支体检查都不变。`HandlerKind` 的 match 集中在 `lower_handle` 一处。

### 6.12 与现有实现的差异

帧链 CPS 已经实现在 `frontend/lower/emit.lain`：`Perform` 沿帧链调用各帧的分派过程，`build_dispatch` 生成 `eff_dispatch`，`emit_abandon_to` 按认领帧精确跳出逃逸循环，`resume` 写结果缓冲后返回状态字 1。仍缺 Fiber：`handle 表达式 with fiber` 能被解析，sema 按 `HandlerKind::Fiber` 接受任意位置的 `resume` 并把 `resume` 的类型取作句柄结果类型，lower 在 `Handle` 分支入口报 `[lower] FiberNotImplemented`。

## 7. 实施顺序

顺序等于依赖顺序：

1. 循环（第 2 节）。`test.lain`、`std/build.lain` 的前置条件。
2. 编译期展开（第 3 节）。`fields_of` 与成员切片是 `test.lain` 与 `std/json.lain` 的前置条件。
3. 模块可见性（第 4 节）。裸 `use` 与隐式 witness 是 `test.lain`、`build.lain` 能编译的前置条件。
4. 效应实例化（第 5 节）。参数化效应是 `test.lain` 的前置条件。
5. 句柄接口与 CPS 实现（第 6 节）。`--test` 的 28 项与 `test.lain` 的 `resume` 用例依赖这一项。
6. Fiber 实现与新增回归用例。
7. 标准库收口：`std/json.lain`、`std/meta/*`、`std/coro.lain`、`std/thread.lain`、`tools/lain_lsp.lain` 逐个编译通过。

每一步之后都跑一遍第 1.2 节的六条，任何一条退化就地修到通过。

## 8. 涉及文件

新增：

- `frontend/lower/eff_cps.lain`
- `frontend/lower/eff_fiber.lain`

修改：

- `frontend/ast/model.lain`：`LoopParam`/`LoopExpr`/`BreakStmt`/`ContinueStmt`/`ComptimeFor`/`SpliceExpr`/`ResumeExpr`；`UseDecl.is_open`；`HandleExpr.kind`；`Module.loop_params`。
- `frontend/ast/parser.lain`：`parse_loop_expr`、`break`/`continue` 的标签与括号组、`comptime for`、`open`、`.[: ... ]`、`with fiber`、`resume`。
- `frontend/sema/hir.lain`：`HirLoop`、`HirExprKind::Loop`、`HirHandle.kind`、`HirHandleArm` 的三个标志位、`HirType::Effect`、新的 `SemaErr` 变体。
- `frontend/sema/types.lain`：`Ctx` 的新字段（`loop_kinds`/`ct_scopes`/`active_mods`/`eff_insts`）、`fields_of_intrinsic`、`eff_allowed` 改为实例比较、`build_generic_fn` 的隐式 witness、UFCS 候选集合、`resume` 检查。
- `frontend/lower/emit.lain`：`lower_loop`、`lower_break`、`lower_continue`、`Handle`/`Perform`/`Propagate` 改为调钩子，保留 `emit_abandon_to`/`emit_eff_check`/`add_eff_data`。
- `frontend/lower/eff_lower.lain`：重写为接口层。
- `kernel/backend/c99.lain`：`lain_fiber_*` 内联实现。
- `kernel/vm/sched.lain`、`kernel/vm/engine.lain`：fiber cap 与调用分派。

文档：

- `docs/stdlib/effects.md`：按两种句柄、帧记录布局、状态字与 `resume` 语义重写。
- `docs/01-lain-ir.md`：帧记录布局、`_eff_top`/`_eff_state`/`_eff_payload` 三块数据、`lain_fiber_*` 保留符号。
- `docs/04-compilation-and-build.md`：`--target` 选项与验收链。
- `docs/HANDOFF-lainc-v3.md`：本方案落地后的状态表与验证记录。
- `AGENTS.md`：旧编译器三条约束保持，补充「`frontend/` 里不要写从 `deref` 字段复制聚合值」的实例说明。

## 9. 验证命令

    # 新前端全套自测
    ./build/lainc_v2 --test

    # 重建 v2（旧编译器作为种子）
    bash build/scratch/build_v2.sh

    # 固定点：v2 生成 v3，v3 生成 v4，逐字节比较
    ./build/lainc_v2_tr.exe driver/cli.lain --c99 > build/v3.c
    clang -O1 -Wl,/STACK:16777216 build/v3.c -o build/lainc_v3.exe
    ./build/lainc_v3.exe driver/cli.lain --c99 > build/v4.c
    cmp build/v3.c build/v4.c

    # 新前端编译 test.lain 并运行
    ./build/lainc_v2_tr.exe test.lain --c99 > build/test_c.c
    clang -O1 -Wl,/STACK:16777216 build/test_c.c -o build/test_c.exe
    ./build/test_c.exe

    # 自举链
    ./build/lainc_v2_tr.exe build.lain --c99 > build/build_runner.c
    clang -std=c99 -O2 -Wl,/STACK:16777216 build/build_runner.c -o build/build_runner.exe
    ./build/build_runner.exe --bootstrap

VM 路径（`--run`）目前不能调用任何 C 库函数：`kernel/vm/engine.lain:211,251` 在外过程调用时查 capability，`kernel/vm/sched.lain` 只建立空的 capability 空间，因此带分配的 `std` 代码在 `--run` 下报 `CapDenied`。验证值请走 `--c99` 加 clang 的路径。
