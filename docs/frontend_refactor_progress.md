# Frontend 重构进度（目标：`src/frontend/` 格式化后 < 6,000 LOC）

更新时间：2026-12-07 18:22

## 1. 当前状态

| 指标 | 数值 |
|---|---|
| 原始（格式化后） | 13,010 |
| 当前（`lainfmt` 格式化后非空行） | **8,704** |
| 目标 | < 6,000 |
| 还需削减 | ~2,700 |

编译状态：`.\build\lainc.exe src\driver\cli.lain --c99` 退出码 0（当前 `build/lainc.exe` 仍是 Wave 2A 版本，用它编译当前源码通过）。

### 各文件格式化后 LOC
| 文件 | LOC |
|---|---|
| sema/checker.lain（已合并 types + intrinsics） | 4332 |
| lower/emit.lain | 1274 |
| ast/parser.lain | 926 |
| sema/ctx.lain | 817 |
| sema/hir.lain | 477 |
| ast/model.lain | 196 |
| resolve / reader / comptime / raw_ast / drop / span | 186 / 156 / 182 / 74 / 53 / 31 |

## 2. 已完成
- Wave 1A：顶层 = Module 0 + `FnMeta`（已通过 bootstrap + `--test`）
- Wave 1B：sema 统一（删除 AST effect 扫描器、`path_tail`、重复 type_size/InstIndex 等）（已验证）
- Wave 2A：扁平 `TokStream` 取代 `RawAst` 树、删除 `ast_out.lain`、parser 去 Frame 栈（已验证）
- Wave 3：删除 `mono.lain`；`ProcBuilder::ptr_off/memzero/memcpy`；emit 大幅精简（子代理，1790→1274）；该阶段曾通过 bootstrap
- 本会话后续：
  - 合并 `types.lain` + `intrinsics.lain` → `checker.lain`（消除 import 头与回调间接层）
  - checker 内大量压缩：`check_expr_as`（Lit/If/Array*/Func 闭包/Call/StructLit）、`check_stmt_one`、`check_match`、`check_handle_expr`、`generic_call_expr`、`dispatch_intrinsic`、`resolve_type`、`populate_module`、enum/call 辅助、`ensure_const`、layout_enum 等
  - ctx.lain、comptime.lain 局部压缩；parser 部分压缩（子代理 1428→926）

## 3. 未验证 / 风险（必须先做）
1. **自上次 `--bootstrap` 通过（Wave 3 之后）起，所有 checker/ctx/comptime/emit/parser 修改都没有跑过 `--bootstrap`、`lainc --test`、`http_build`、`build_runner --test`。** 只验证了「旧 lainc 能编译 cli.lain」。
2. 需运行：
   - `.\build\build_runner.exe --bootstrap`（首次因声明顺序变化可能 stage2.c != stage3.c：先 `lainc_stage2.exe --test`，复制为 `build\lainc.exe`，再 bootstrap 一次确认不动点）
   - `.\build\lainc.exe --test`
   - `.\build\http_build.exe`、`.\build\build_runner.exe --test`
3. 子代理 Parser Compactor 因配额耗尽（429）中止，其 parser.lain 中间状态已能编译，但是否完整未知。

## 4. 未完成计划（预计削减量）
1. 验证（见上）并同步 `bootstrap/lainc_boot.c`、`build/lainc.exe`。
2. **checker.lain 4332 → ~2400（-1900）**：
   - `check_expr_as` 仍 ~600 行：抽取 `Ident`/`Field`/`Splice`/`Cast`/`Perform`/`Reloc`/`Index`/`Loop`/`Block` 分支为独立小函数，复用 `flush_*_buf`
   - `check_stmt_one`（`For`/`TupleLet` 用 helper 构造 HIR）、`build_generic_fn`（~170 行，与 `generic_call_expr`/`instantiate_generic_*` 共享 enter/exit 泛型实例上下文）
   - 合并 `instantiate_generic_type`/`instantiate_generic_module`/`instantiate_effect_call_core`
   - `check_module_sig`（136 行）、`unify_type_slot`、`bind_witness_param` 家族压缩
   - 清理仅调用一次的 `try_*`/`*_impl` 包装、`slice_of_impl`、`source_dir_impl`
   - 去掉 `check_expr_cb` 回调（现在同文件可直接调用 `check_expr_as`）及 `stub_check_expr`
3. **ctx.lain 817 → ~550**：`deinit_ctx`/`new_ctx_with_alloc` 用宏式循环或结构化 deinit；`intern_fn_ptr`、`resolve_path_sym`、`lookup_*_sym` 压缩；删除不再使用的 helper
4. **hir.lain 477 → ~300**：删除只被一处使用的 `add_*`/`*_at` 包装，调用方直接用 `.push/.get`（同步改 emit.lain）
5. **emit.lain 1274 → ~1000**：`lower_expr`（~400 行）按 Handle/Perform/Context 拆分共享 helper；`lower_resume_arm_proc`/`lower_coro_fn_proc` 合并
6. **parser.lain 926 → ~750**：继续合并逗号分隔列表循环（`parse_arg_list`/`parse_init_list`/`parse_field_defs`/`parse_witness_list`/`parse_context_list`），压缩 `parse_primary`/`parse_postfix`/`parse_block_body`
7. 最终：格式化测量 < 6,000，跑完整测试，更新 `bootstrap/lainc_boot.c`。

## 5. 经验备忘
- `toks.get_mut(i).field = v` 不会写入，必须 `let m: Mut(T) = ...; m.field = v;`
- `.take()` 之后不要再读该容器 len
- 语言限制：无 `else if let` 链式后接普通 `else` 在某些位置会 parse 失败；`if let ... = f()! {` 中的 `!` 后跟 `{` 会 parse 失败（先 `let`）；不支持 `Return(Some(x))` 嵌套模式；`match` 整数字面量分支类型不匹配时用 if/else 链或数组索引；`if/else if` 表达式各分支需同类型（`u8` 需 `as u8`）；嵌套 `func` 不捕获外部局部变量；表达式位置的 `Foo { .. }` 结构字面量在 `and` 条件里会 parse 失败。
- 阻塞：模型配额（429）会导致子代理中断；剩余工作建议在主会话内顺序完成。
