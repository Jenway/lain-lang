# 提案：将 `Ctx.src_text` 升级为 `StringView::Self` 并消除 `sema/` 冗余 `text: Slice(u8)` 透传

## 1. 目标

在 `src/frontend/sema/` 中，`text: Slice(u8)` 作为源码文本被重复透传了 **200+ 次**，而 `Ctx` 结构体本身就已经持有了 `src_text`。

本次改造完成两件事：
1. 将 `Ctx.src_text` 的类型从裸字节切片 `Slice(u8)` 改为 `std::str::StringView::Self`。
2. 在 `src/frontend/sema/` 内部，凡是已经携带 `c: Mut(Ctx)` 或 `c: Ref(Ctx)` 的函数，一律移除冗余的 `text: Slice(u8)` 参数，统一从 `c.src_text` 读取。

## 2. 边界与兼容性

- **保持外部入口签名不变**（不改动 `src/driver/pipeline.lain` 和 `src/frontend/expand/macros.lain`）：
  - `check_module_with_target_alloc(ast, text, target_os, alloc)`
  - `check_module(ast, text)`
  - `new_ctx_with_alloc(text, target_os, alloc)`
  这几个入口只在最外层将 `text` 包装为 `StringView::from_bytes(text)` 存入 `Ctx.src_text`。
- **保持回调标量 ABI**：
  - `Ctx.check_expr_cb` 与 `resolve_type_raw` 的 `text` 参数可以直接去掉（内部从 `c.src_text` 读取），但继续保持标量 `u32` 参数/返回。
- **不改 `Span::slice`、`ident_name`、`std/str.lain`** 等跨目录 API。

## 3. 核心 API（`src/frontend/sema/ctx.lain`）

```lain
use import("std::str")::{ StringView };

// Ctx 字段:
src_text: StringView::Self,

// 辅助函数:
pub let src_slice = func(c: Ref(Ctx), sp: Span) -> Slice(u8) {
  return Span::slice(sp, c.src_text.raw);
};
```

- `report_sema_err` 中使用 `c.src_text.raw`。
- `sema/` 内凡原来写 `Span::slice(sp, text)` 且有 `c` 的地方，改为 `src_slice(c, sp)`。
- `sema/` 内凡原来把 `text` 传给 `ident_name(_, text)`、`eff_callee_name(_, text, _)`、`is_type_param_expr(_, text, _)`、`source_dir_impl(c, text, ...)` 等不带 `c` 的纯函数时，传入 `c.src_text.raw`。

## 4. 验证要求

- `src/frontend/sema/` 内不再有带 `c: Mut(Ctx)` 或 `c: Ref(Ctx)` 却又重复接收 `text: Slice(u8)` 的函数。
- `.\build\build_runner.exe --verify` 通过（`stage2.c == stage3.c`）。
