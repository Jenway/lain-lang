# Context（动态隐式上下文）

`context` 为 Lain-Lang 提供**沿调用链隐式传递运行时能力与依赖**的机制（如内存分配器 `allocator`、命令行环境 `cli_env`、输出/日志句柄等），避免在每个中间函数签名上显式透传长串环境参数。

---

## 1. 声明与绑定语法

### 1.1 声明上下文槽位 (`context`)

使用 `context` 在模块级声明一个带默认值的隐式上下文槽位：

```lain
pub context allocator: Allocator::Self = Allocator::system();
pub context temp_allocator: Allocator::Self = Allocator::system();
```

* 每个 `context` 槽位本质上是**线程局部（TLS）作用域变量**，在未显式覆盖时读取其默认值表达式。

### 1.2 函数签名中的上下文区 (`@{ ... }`)

函数可以在 `?{ ... }` 与 `!{ ... }` 之间声明所需读取的上下文列表：

```lain
pub let new = func() @{ allocator } -> Self {
  return Self { buf: ..., len: 0, cap: 0, alloc: allocator };
};

let parse_args = func() @{ cli_env } !{ OomErr } -> Args {
  ...
};
```

* `@{ ctx1, ctx2 }` 声明该函数体内会访问 `ctx1`、`ctx2`；
* **缺省行为**：不写 `@{ ... }` 时代表函数不依赖或自动按作用域解析已声明的上下文。

### 1.3 作用域覆盖 (`@{ ctx: expr } { ... }`)

在任意调用块外层，可以用 `@{ ... } { ... }` 临时替换某个上下文绑定；离开该作用域块时自动恢复原值（即使通过 `return` 或中止性 `effect` 退出也会安全恢复）：

```lain
@{ allocator: arena_alloc } {
  let v = Vec(u64)::new();
  ...
};
```

---

## 2. `concept`、`context` 与 `effect` 的职责分工

Lain 将现代语言中常混用的三类能力严格正交拆分开来：

| 机制 | 语法区 | 生命周期 / 阶段 | 核心用途 | 开销模型 |
| :--- | :--- | :--- | :--- | :--- |
| **`concept` (`sig`)** | `?{ T: Type, Sc: Scheduler }` | **编译期** | 类型/模块契约、静态多态、Witness 约束 | 静态单态化消除，**零运行时开销** |
| **`context`** | `@{ allocator, cli_env }` | **运行期数据** | 沿调用栈隐式传递服务、分配器、配置与环境句柄 | 读写 TLS/上下文槽位，**不改变控制流** |
| **`effect`** | `!{ OomErr, Yield }` | **运行期控制流** | 非局部控制转移（中断报错、可恢复挂起 `resume`） | `perform` / `handle ... with`，**只管控制流不管数据 I/O** |

### 设计原则
* **不要用 `effect` 做数据通道或依赖注入**：例如 `Writer` / `Sink` 或 `Allocator` 传递属于能力/对象，应走 `concept`（静态零开销）或 `context`（动态隐式环境），不要用 `effect op write(...)` 来当回调。
* **需要让控制流可中断或可恢复时才用 `effect`**：例如 `OomErr`、`ParseFail`、协程挂起 `Yield`。
* **将 `context` 与 `concept` 配合使用**：数据结构通过 `concept` 保持抽象（如 `Scheduler`、`Writer`），运行时全局或区域性依赖通过 `context`（如 `allocator`、`cli_env`）注入。
