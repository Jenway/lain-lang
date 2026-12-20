# 提案：`src/` 望远镜式转发与冗余包装函数调查

## 1. 背景与目标

在 `src/` 中频繁出现类似以下的纯转发包装链：

```lain
pub let check_module_with_target = func(ast, text, target_os) {
  return check_module_with_target_alloc(ast, text, target_os, Allocator::system())!;
};

pub let check_module = func(ast, text) {
  return check_module_with_target(ast, text, host_os())!;
};
```

实测 `check_module_with_target` 在全仓 **0 个外部调用**，纯粹是历史叠加产生的中间转发层。

本次先做**只读全面调查**，不直接改源码，输出结构化清单，方便后续按收益高低逐批清理。

---

## 2. 调查范围与判定标准

扫描 `src/` 全部 `.lain` 文件，识别以下 4 类冗余包装：

1. **零外部调用的中间转发函数**：函数体只有 1 条 `return other_fn(...)`（可带 `!`），且全仓除自己和转发链外没有调用点。
2. **望远镜式命名族**：同前缀存在 `foo` / `foo_with_target` / `foo_with_alloc` / `foo_with_target_alloc` / `foo_core` / `foo_impl` / `foo_ex` 等多层重载变体。
3. **单一调用点的转发壳**：仅被 1 处调用且只补了固定默认值（如 `Allocator::system()`、`host_os()`、`false`、`Option::none()`）。
4. **可通过 `context` / 结构体默认值收敛的参数透传**：反复把 `target_os`、`alloc`、`c: Mut(Ctx)` 等只传不用的参数往下透传的浅包装。

---

## 3. 输出要求

产出一份 Markdown 报告 `docs/07-wrapper-audit-report.md`，包含：
- 按模块分组的冗余包装表：`| 函数名 | 定义位置 | 调用数 | 转发目标 | 建议动作（删除/内联/合并） |`
- 重点高收益清理候选 Top 10（附调用链简图）
- 区分“可安全直接删除”与“需保留对外 API 契约”
- 注意：**本轮严格只读，不修改任何 `.lain` 源码**。
