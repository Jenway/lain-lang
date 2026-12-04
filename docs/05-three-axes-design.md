# Lain-Lang 三轴正交设计方案：`?{}` / `@{}` / `!{}` 职责分离

> 状态：已定稿（待分阶段实现）  
> 相关文档：[03-lain-meta.md](03-lain-meta.md)、[modules.md](stdlib/modules.md)、[concepts.md](stdlib/concepts.md)

---

## 1. 动机：为什么要调整现有设计

在目前的实现中，`?{ ... }` 同时承担了**编译期类型约束**与**策略/上下文依赖注入**两类完全不同的职责，在编译器自举与标准库演进中暴露出三个实际痛点：

1. **策略参数污染静态类型身份（Type Splitting）**  
   `Vec(T) ?{ al: Allocator = SystemAlloc }` 将分配器放进了函子参数，导致 `Vec(u64) ?{ al: SystemAlloc }` 与 `Vec(u64) ?{ al: ArenaAlloc }` 成为互不兼容的 `Self` 类型。像 `AstModule()` 这类数据结构一旦默认绑定 `SystemAlloc`，下游数百个只读消费函数就无法接入 `ChunkArena`。
2. **中间层透传与单态化膨胀**  
   诸如 `io::Sink`、`Allocator` 等环境策略放在 `?{}` 里，会导致整条调用链被动透传参数，并按每一种 `Sink` / `Allocator` 组合复制生成多份机器码或 C 代码。
3. **构造器重复与约束语法冗长**  
   为了兼顾默认堆与 Arena，容器被迫维护 `new()` 与 `with_alloc(a)` 两套构造接口；同时，`?{ eq: Eq(K), hash: Hash(K) }` 强制为每个纯粹的能力约束命名局部字典变量。

---

## 2. 核心原则：三轴正交分离

将函数与模块头部的后缀能力严格拆分为互不重叠的三条正交符号轴（避免 `with` 与现有 `handle ... with { ... }` 语法冲突）：

| 机制 | 职责 | 是否影响静态类型 / ABI | 触发时机 |
| --- | --- | --- | --- |
| **`?{ ... }`** | 类型约束、关联类型变换与并发安全约束（`ThreadSafe`） | **是**（参与类型检查与函子/泛型实例化） | 编译期 |
| **`@{ ... }`** / **`@{ const ... }`** | 上下文策略与环境句柄注入（`allocator`、`sink` 等） | **否**（不改变容器 `Self` 类型，不改变通用 `Fn` ABI） | 作用域动态绑定（或 `@{ const ... }` 编译期特化） |
| **`!{ ... }`** | 纯控制流效应（错误中止、异常跳转、`Yield`/异步） | **是**（效应行进入函数类型与 `Fn` 签名） | 运行期控制流 |

一句话边界：**`?{}` 决定“是什么类型与约束”，`@{}` 决定“在什么环境资源下运行”，`!{}` 决定“异常或挂起时如何跳转”。**

---

## 3. 详细规范

### 3.1 `?{ ... }`：类型约束与类型变换

1. **无名 Concept 约束（默认）**  
   当函数体或模块只需要类型满足某项能力、而不需要局部替换特定实现时，省略字典变量名：
   ```lain
   let FreqMap = func(K: Type) ?{ Comparable(K), Hashable(K) } -> Module {
     ...
   };
   ```
   在作用域内直接通过 `K::eq(a, b)`、`K::hash(k)` 或运算符调用，由编译器按当前词法作用域内唯一匹配的 Witness 自动解析；仅当需要显式覆盖特定实现时才具名指定（如 `?{ Monoid(i64): IntProd }`）。

2. **类型变换与关联类型推导（`Y : SomeThing(X)`）**  
   编译期从已知类型 `X` 计算或提取关联类型 `Y` 并引入当前作用域：
   - 关联类型提取：`?{ Input: Type, Iterable(Input), Elem: Input::Item, Comparable(Elem), Hashable(Elem) }`
   - 纯类型函数变换：`?{ X: Type, let Y = InnerOf(X) }`
   - **单向推导规则**：输入类型必须可由调用实参推导得出；输出类型由约束唯一确定，不反向求解输入类型。

---

### 3.2 `@{ ... }`：上下文策略、`Allocator` `sig` 与隐式上抛

1. **根默认值属于 Context Key，而不属于函数参数**  
   默认值只定义在上下文键声明处（消除魔法数字 `0` 与缩写 `al`）：
   ```lain
   pub context allocator: AllocHandle = AllocHandle::system();
   pub context sink: SinkHandle = SinkHandle::stdout();
   ```
   构造函数上只声明“依赖该上下文”（不写默认值）：
   ```lain
   pub let new = func() @{ allocator } -> Self {
     return Self { /*...*/ allocator: allocator };
   };
   ```
   - `new()` 永远读取当前活跃的 `allocator`（天然向调用方上抛）；
   - 若一路上抛到 `main()` 均未被 `@{}` 块覆盖，则自然落到 `context allocator` 的根默认值 `AllocHandle::system()`；
   - 需要强行豁免外层块并落地系统堆时，单点覆盖 `@{ allocator: SystemAlloc }` 即可。

2. **引入 `Allocator` `sig` 与自动装箱为 `AllocHandle`**  
   所有分配器（无状态的 `SystemAlloc`、`MiAlloc`，以及有状态的 `ChunkArena`）统一实现 `Allocator` `sig`；  
   底层 `AllocHandle` 采用双字瘦句柄 `{ ctx: u64, vtable: Ref(AllocVtable) }`（16 字节）：
   - 无状态分配器（`SystemAlloc`、`MiAlloc`）：`ctx = 0`，`vtable` 指向静态分派表；
   - 有状态分配器（`scratch: ChunkArena`）：`ctx = mut_of(scratch) as u64`，`vtable` 指向 `ChunkArena` 分派表；
   - 编译器在 `@{ allocator: ... }` 处按 `Allocator` `sig` 自动装箱。

3. **统一容器类型与单构造器**  
   容器结构体内部统一保存 `allocator: AllocHandle`，`Vec(u64)`、`FreqMap(Slice(u8))`、`AstModule` 在全库永远只有唯一静态类型，淘汰 `new` / `with_alloc` 双重接口。

4. **块级隐式上抛与异常安全恢复（TLS 上下文槽位）**  
   `@{ allocator: ... }` 不进入中间层函数签名，也不改变 `Fn(...)` 回调 ABI：
   - 进入 `@{ ... } { body }` 块：保存旧 TLS 槽位 → 写入新值；
   - 离开块（含 `!{ OomErr }` 非局部跳转退出）：恢复旧值；
   - `::new()` 读取一次当前线程槽位存入 `Self.allocator`；后续 `push` / `reserve` / `deinit` 直接使用 `self.allocator`。

---

### 3.3 `@{ const ... }`：显式编译期单态化（零开销热路径）

对性能极度敏感的热循环或全局切换（如 `main` 切换 `MiAlloc`），允许显式要求编译期单态化：
- 块级特化：`@{ const allocator: MiAlloc } { ... }` / `@{ const allocator: scratch } { ... }`
- 热函数声明：`let lex_hot = func(src: Slice(u8)) @{ const allocator: Allocator } !{ OomErr } -> Vec(Slice(u8))`

**核心性质**：
- **类型依然统一**：`@{ const ... }` 不修改 `Vec(T).Self` 布局，不同 `@{ const ... }` 块中创建的 `Vec(T)` 依然是**同一个静态类型**；
- **块内零开销直调**：在特化副本中，编译器将已知 `vtable` 常量折叠为静态直调并内联（例如 `ChunkArena::alloc` 内联为 bump-pointer 指令）；
- **跨边界安全兜底**：容器逃逸到外层通用函数时，仍携带完整 `AllocHandle` 字段，扩容和 `deinit` 依然安全。

---

### 3.4 多线程与并发安全约束（禁止隐式继承）

1. **禁止隐式继承**：新线程（`thread::spawn` / `ThreadPool`）启动时，所有 `@{}` 上下文槽位**一律重置为根默认值**（如 `AllocHandle::system()`），绝不静默继承父线程的局部 `ChunkArena`。
2. **显式继承受 `?{ ThreadSafe(...) }` 约束**：
   ```lain
   pub let spawn_with = func(work: Fn((Mut(u8)) -> c_uint), arg: Mut(u8))
     ?{ ThreadSafe(allocator) }
     @{ allocator }
     -> Thread
   { ... };
   ```
   - `SystemAlloc` / `MiAlloc` / 带锁分配器实现 `ThreadSafe`，可显式传入子线程；
   - 非线程安全的局部 `ChunkArena` 不实现 `ThreadSafe`，试图跨线程传入时在编译期直接报错拦截。

---

### 3.5 `!{ ... }`：纯控制流效应

`effect` 系统严格保持**仅处理控制流**（`OomErr`、`SemaFail`、`Yield` 等），不承载 `Allocator` 或 `Sink` 等环境依赖注入，外层通过 `handle ... with { ... }` 接管控制流并配合 `ChunkArena::drop` 安全收尾。

---

## 4. 完整示例

```lain
let FreqMap = func(K: Type) ?{ Comparable(K), Hashable(K) } -> Module {
  pub let Self = struct {
    // ... 桶与计数
    allocator: AllocHandle,
  };

  pub let new = func() @{ allocator } -> Self {
    return Self { /*...*/ allocator: allocator };
  };

  pub let inc = func(map: Mut(Self), key: K) !{ OomErr } {
    let hash: u64 = K::hash(key);
    if K::eq(slot_key, key) { /*...*/ }
  };
};

let count_frequencies = func(input: Ref(Input))
  ?{ Input: Type, Iterable(Input), Elem: Input::Item, Comparable(Elem), Hashable(Elem) }
  !{ OomErr }
  -> FreqMap(Elem)
{
  let freq = FreqMap(Elem)::new();
  for item in input {
    freq.inc(item)!;
  };
  return reloc(freq);
};

let lex_hot = func(src: Slice(u8))
  @{ const allocator: Allocator }
  !{ OomErr }
  -> Vec(Slice(u8))
{
  let out = Vec(Slice(u8))::new();
  return reloc(out);
};

let write_report = func(freq: Ref(FreqMap(Slice(u8)))) @{ sink } {
  sink.write("unique = ");
  sink.write_u64(freq.len());
};

pub let main = func() -> u64 {
  @{ const allocator: MiAlloc } {
    let scratch = ChunkArena::new();

    let exported_opt = handle (
      @{ const allocator: scratch } {
        let tokens = lex_hot(load_source())!;
        let temp_freq = count_frequencies(ref_of(tokens))!;
        write_report(ref_of(temp_freq));

        let exported = FreqMap(Slice(u8))::new() @{ allocator: MiAlloc };
        exported.inc("total_unique")!;

        Option(FreqMap(Slice(u8)))::some(reloc(exported))
      }
    ) with {
      return(val) => val,
      oom(_) => Option(FreqMap(Slice(u8)))::none(),
    };

    ChunkArena::drop(mut_of(scratch));
    return match exported_opt {
      Some(_) => 0,
      None => 1,
    };
  }
};
```

---

## 5. 分阶段落地路径

1. **Phase 1 — 标准库 `AllocHandle` 统一（零语法改动）**：  
   在 `std/mem.lain` 中定义统一的 `AllocHandle`（`{ ctx, vtable }`）与 `AllocHandle::system()` / `ChunkArena::allocator()`，将 `Vec`、`HashMapU64`、`RawAst`、`AstModule`、`HirModule`、`IrModule` 收敛到单一静态类型，消除 `?{ al: Allocator }` 导致的函子分裂。
2. **Phase 2 — `?{}` 无名约束、关联类型推导与 `ThreadSafe` 契约**：  
   在 `frontend/ast/parser.lain` 与 `frontend/sema/` 中支持 `?{ Comparable(K) }` 无名约束语法与 `Elem: Input::Item` 关联类型绑定。
3. **Phase 3 — `context` / `@{}` / `@{ const }`**：  
   在前端、lowering 与 IR 优化中实现 `context` 根声明、`@{ ... }` TLS 压栈/恢复降级，以及 `@{ const ... }` 函数特化与 vtable 常量折叠。
