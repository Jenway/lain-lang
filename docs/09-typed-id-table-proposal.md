# 提案：强类型 ID 访问器（消除 `sema/` 内 155+ 处 `.idx as u64` / `decl_id as u64`）

## 1. 现状问题

`src/frontend/sema/` 中已有强类型 ID（`DeclId`、`ExprId`、`StmtId`、`HirExprId`、`HirFnId`、`HirLocalId`、`TypeId`），但访问 `AstModule` / `HirModule` 时仍到处退回裸整数：

```lain
let Let(gld) = ast.decls.get(gf.decl_id as u64) else { ... };
let ex = ast.exprs.get(e.idx as u64);
let sp = ast.expr_spans.get(e.idx as u64);
```

当前仅 `src/frontend/sema/` 内就有 **155 处** `.idx as u64` / `decl_id as u64` 重复转换（`types.lain` 48、`checker.lain` 24、`stmt_check.lain` 9、`comptime_cond.lain` 9、`hir.lain` 9、`ctx.lain` 7）。

## 2. 方案（零破坏、零运行时开销）

1. **在 [ast/model.lain](file:///d:/codeFiles/lain-lang/src/frontend/ast/model.lain) 中提供强类型访问器**（`as u64` 只出现一次）：
   - `decl_at(ast, id: DeclId) -> Decl`
   - `decl_span_at(ast, id: DeclId) -> Span`
   - `expr_at(ast, id: ExprId) -> Expr`
   - `expr_span_at(ast, id: ExprId) -> Span`
   - `stmt_at(ast, id: StmtId) -> Stmt`
2. **在 [ctx.lain](file:///d:/codeFiles/lain-lang/src/frontend/sema/ctx.lain) 中将 `decl_id: u32` 收敛为 `decl_id: DeclId`**（`GenericFnDef`、`FnMeta`、`ConstDecl`）。
3. **分批替换 `src/frontend/sema/` 内全部 `.idx as u64` / `decl_id as u64`**，误传 `ExprId` 给 `decl_at` 直接触发编译期类型错误。
4. 每批完成后运行 `.\build\build_runner.exe --verify`（要求 `stage2.c == stage3.c`）。
