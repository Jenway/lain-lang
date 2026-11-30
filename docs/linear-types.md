# 线性类型与借用：设计讨论稿

状态：讨论稿，尚未进入实现。当前编译器没有线性类型、没有借用块、没有区域变量。本文记录设计方向与未定项，供实现前评审。

## 1. 要解决的问题

v2 编译器的 `macro_nested_quote` 用例暴露了一个真实缺陷：

```
driver/macros.lain:435   let src_buf: Vec(u8) = Vec(u8)::new();
driver/macros.lain:474   compile_ir_clean(src_buf.as_slice(), ...)
driver/macros.lain:476   irs.push(reloc(ir));
                         返回时 src_buf 析构，缓冲区释放
```

`compile_ir_clean` 把 `src_buf` 的字节当作源文件，HIR 的 `HirFn.name` 与 IR 的 `Proc.name` 保存为指向这段文本的 `Slice`。`src_buf` 释放后，宏执行时 `kernel/vm/sched.lain:15` 的 `find_entry` 用 `str::eq(p.name, name)` 读取已释放内存。ASan 报告 heap-use-after-free。

问题的本质：视图的生命周期没有被存储的生命周期约束。类型系统目前无法表达这个约束。

## 2. 不采取的方案

- `return scope` 这类参数标注：只回答单次调用的逃逸，规则不完整，不可组合。
- Rust 风格借用检查器：用别名分析追踪引用的有效期，规则复杂，覆盖的是所有权问题的一部分。

## 3. 设计方向

### 3.1 线性性属于资源，不属于类型

不给任意类型贴 `linear` 标签。线性性来自所有权：

- 类型有析构（显式或从字段递归推导），它就是资源类型；
- `u64`、`Point`、`Option(u64)` 没有析构，可以自由复制；
- `Block` 有析构，`Buffer` 含 `Block`，因此 `Buffer` 是资源；`Option(Buffer)` 同样是资源；
- 需要线性的普通数据，包一层资源包装（例如 `Ticket { id: u64 }` 带析构）。

### 3.2 Concept 表达约束

```lain
pub let IsLinear = sig {
  pub let Self: Type;
};
```

约束写在 `?{}` 里，不产生运行时字典：

```lain
let consume_it = func(r: R) ?{ R: Type, IsLinear(R) } -> ()
```

编译器从结构推导 `IsLinear`：有析构的类型成立，包含资源字段的结构体与容器成立。用户模块不能伪造一个类型的 `IsLinear` 见证。

### 3.3 消费规则

- 资源值不能隐式复制；移动写 `reloc(a)`。
- 每条控制流路径必须消费一次；没有显式消费的分支在作用域结束时由编译器插入 `consume`。
- 显式消费用 `consume(a)`；消费后变量不可再用。

### 3.4 借用块与区域

引用只能由借用块产生：

```lain
borrow buffer as view {
  // view 是只读视图，带区域变量 r
}
// 块结束，buffer 恢复
```

`borrow_mut` 给出唯一可变视图。规则：

1. `borrow` 引入新的区域变量 `r`，块内从所有者派生的 `Slice`、`Ref`、`Mut`、`Range` 都带 `r`；
2. 块的返回类型不能包含 `r`。

所有者被移进块，块内没有别名可以修改它；独占性来自所有权转移，不做别名分析。函数返回派生视图时，签名出现区域变量（可推断），例如：

```lain
let sub = func(s: Slice(r, u8), lo: u64, hi: u64) -> Slice(r, u8)
```

### 3.5 多重度

不写数字。`?{}` 位置隐含编译期擦除；运行期参数默认无限制；需要恰好一次的绑定由 `IsLinear` 约束表达。若将来需要分级，可在 Concept 上扩展等级参数，不在绑定上写 `0/1/ω`。

## 4. 当前实现范围

本轮只做两件事：

1. 新增 `std/buffer.lain`：定长、不可变、拥有缓冲区的 `Buffer` 类型。
2. 修改 `driver/macros.lain` 的宏定义编译：把生成的宏源码放进 `Buffer`，由 `MacroDef` 持有，保证 `Proc.name` 的切片不悬空。

线性类型、借用块、区域变量、`IsLinear` 约束均未实现。它们需要的语法、类型检查与迁移工作另行评估。

两代编译器在所有权上的现状差异（自举过程中实测）：

- 旧编译器（`src/`）已经有一套朴素的移动规则：形状带析构的类型视为非 `Copy`，`let x = deref(p).field` 是移动（运行期把源字段清零），`let x = <局部变量>` 直接报 `implicit copy of !Copy`，作用域结束插入析构调用；
- 新前端（`frontend/`）没有这套规则：聚合赋值一律复制，不插入析构调用，只有显式写 `drop_at(x)` 才生成析构；
- 因此，在自举链路上编写的代码不得依赖「把资源聚合从 `deref` 字段读出后继续使用原字段」，也不得依赖资源被自动回收。`frontend/lower/emit.lain` 的 `emit_abandon` 曾用局部变量接住 `ctx.escapes`，在旧编译器下等同于把该字段移走，导致后续判断读到空向量。

## 5. 未定项

- `IsLinear` 的见证如何由编译器派生并防止伪造；
- `borrow` 的语法与区域变量是否显式书写；
- 资源类型的赋值复制是否一律禁止，还是由类型声明选择；
- 与效果系统的交互：效果处理期间资源的所有权如何保持；
- 与现有 `Mut` 调用点的迁移成本。
