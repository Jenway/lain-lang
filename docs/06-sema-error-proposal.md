# 提案：简化 `SemaFail` 错误抛出路径（去除 `pending_detail` 与 `report_sema_err` 耦合）

## 1. 背景与问题

当前 [ctx.lain](file:///d:/codeFiles/lain-lang/src/frontend/sema/ctx.lain) 中的错误抛出函数长这样：

```lain
pub let fail_sema = func(c: Mut(Ctx), kind: SemaErrKind, sp: Span) !{ SemaFail } -> Never {
  let err = SemaErr { kind: kind, span: sp, detail: c.pending_detail };
  report_sema_err(c, err);
  perform SemaFail::fail(err);
};
```

存在 3 个问题：
1. **隐式可变侧信道**：`sema_note(c, "...")` 先把字符串写进 `c.pending_detail`，再调 `fail_sema`。这是典型的时间耦合，中间路径提前返回会把脏字符串带到下一次错误。
2. **抛出处重复上报**：[checker.lain#L1019-L1023](file:///d:/codeFiles/lain-lang/src/frontend/sema/checker.lain#L1019-L1023) 的顶层 `handle` **已经**调用了 `report_sema_err(c, e)`，`fail_sema` 内部的 `report_sema_err` 是多余的职责混淆。
3. **无意义的 `Ctx` 参数耦合**：抛出一个 `SemaFail` 异常本身并不需要访问 `Ctx`。

---

## 2. 本次改造范围（Phase 1：最小无痛重构）

保持 `SemaErr { kind: SemaErrKind, span: Span, detail: Slice(u8) }` 结构不变，以免影响 `src/driver/`、`src/frontend/expand/macros.lain` 或错误文本输出。

### 2.1 修改 [ctx.lain](file:///d:/codeFiles/lain-lang/src/frontend/sema/ctx.lain)
- 从 `Ctx` 结构体及 `new_ctx_with_alloc` 中移除 `pending_detail` 字段。
- 移除 `sema_note` 函数（注意：`witness.lain` 的 `sig_note` 仅在 `explain == true` 时打印诊断，改为直接调用 `diag::emit_msg` 或保留在 `report_sema_err` / `sig_note` 内用 `diag` 输出，不经过 `pending_detail`）。
- 简化 `report_sema_err(c, err)`：去掉 `c.pending_detail` 回退逻辑，只读 `err.detail`。
- 用两个**纯粹、不带 `Ctx` 参数**的抛错函数替换 `fail_sema`：

```lain
pub let fail = func(kind: SemaErrKind, sp: Span) !{ SemaFail } -> Never {
  perform SemaFail::fail(SemaErr { kind: kind, span: sp, detail: no_name() });
};

pub let fail_with = func(kind: SemaErrKind, detail: Slice(u8), sp: Span) !{ SemaFail } -> Never {
  perform SemaFail::fail(SemaErr { kind: kind, span: sp, detail: detail });
};
```

### 2.2 迁移 `src/frontend/sema/` 内全部调用点
- 将所有 `sema_note(c, "..."); fail_sema(c, kind, sp);` 两行写法替换为：
  ```lain
  fail_with(kind, "...", sp);
  ```
- 将所有单独的 `fail_sema(c, kind, sp)` 替换为：
  ```lain
  fail(kind, sp);
  ```
- 将 [hir_builders.lain](file:///d:/codeFiles/lain-lang/src/frontend/sema/hir_builders.lain) 中的 `fail_note(c, kind, note, sp)` 同步清理或直接替换为 `fail_with(kind, note, sp)`。
- 顶层 [checker.lain#L1019-L1023](file:///d:/codeFiles/lain-lang/src/frontend/sema/checker.lain#L1019-L1023) 的 `handle` 保持不变，由它统一调用 `report_sema_err(c, e)`。

### 2.3 涉及文件
仅限 `src/frontend/sema/` 下的文件：
- `ctx.lain`
- `checker.lain`
- `closure.lain`
- `consts.lain`
- `ct_reflect.lain`
- `effects.lain`
- `hir_builders.lain`
- `intrinsics.lain`
- `literals.lain`
- `match_check.lain`
- `ownership.lain`
- `symbols.lain`
- `types.lain`
- `types_unify.lain`
- `witness.lain`

### 2.4 验证要求
- 禁止遗留 `pending_detail` 或 `fail_sema`（`rg -n "pending_detail|fail_sema" src/` 为空）。
- 运行 `.\build\build_runner.exe --verify`，要求 `[build] fixed point OK (stage2.c == stage3.c)`。

---

## 3. 后续可选（Phase 2，不在本次范围内）

把现有的 `detail` 字符串（如 `"LinearNotConsumed"`、`"AddrOfRef"`、`"VariantHasPayload"`）逐步收敛为 `SemaErrKind` 的强类型枚举变体，彻底删除 `SemaErr.detail: Slice(u8)`。
