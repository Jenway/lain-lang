# Lain 代码美学与风格规范

本文档定义 `lain-lang` 编译器（`src/`）与标准库（`std/`）的代码风格与设计准则。目标不是“凑格式”，而是让每一行代码在人类 review 和后续维护时都**一眼能读懂、结构干净、没有噪音**。

---

## 1. 大括号与换行（K&R，禁止压行）

### 1.1 语句块永远用 K&R 多行写法
左大括号 `{` 与头部同行，内部语句换行并缩进 **2 个空格**，右大括号 `}` 独占一行。

```lain
// Good
if a < b {
  return a;
}

// Bad — 不要把语句块压成一行
if a < b { return a; }
```

### 1.2 值选择使用 `if` 表达式（类似三元运算符）
当只是根据条件在两个纯值之间选择时，使用 `if` 表达式，避免出现“两种合法写法”：

```lain
// Good
let sign: i64 = if x < 0 { -1 } else { 1 };

// Bad
if x < 0 { return -1; } else { return 1; }
```

### 1.3 一行只放一条语句
禁止把多条语句、整个 `match`、或 `let` + `if` + `return` 挤在同一行。

```lain
// Bad
let callee_type_sym = func(ast: Ref(AstModule()), text: Slice(u8), c: Mut(Ctx), callee: Expr, sp: Span) !{ OomErr, SemaFail } -> Option(SymEntry) { return match callee { Ident(nsp) => lookup_type_sym(c, Span::slice(nsp, text)), Path(r) => resolve_path_sym(ast, text, c, r), _ => Option(SymEntry)::none() } };

// Good
let callee_type_sym = func(
  ast: Ref(AstModule()),
  text: Slice(u8),
  c: Mut(Ctx),
  callee: Expr,
  sp: Span,
) !{ OomErr, SemaFail } -> Option(SymEntry) {
  return match callee {
    Ident(nsp) => lookup_type_sym(c, Span::slice(nsp, text)),
    Path(r) => resolve_path_sym(ast, text, c, r),
    Field(f) => if let Some(mi) = resolve_module_expr(ast, text, c, f.base, sp) {
      mod_lookup(c, mi, Span::slice(f.field, text))
    } else {
      Option(SymEntry)::none()
    },
    _ => Option(SymEntry)::none(),
  };
};
```

### 1.4 函数与块之间保留一个空行
相邻的顶层 `let ... = func(...)`、结构体定义和重要逻辑段之间保留一个空行。

---

## 2. 长函数签名：每参数一行

当函数签名超过约 **90 列**，或者参数个数 **> 3** 时，每个参数独占一行，尾随逗号，效果行与返回类型跟在 `) ` 之后：

```lain
let check_sig_type = func(
  ast: Ref(AstModule()),
  text: Slice(u8),
  c: Mut(Ctx),
  mi: u32,
  fd: FieldDef,
  sig_mod: u32,
  explain: bool,
) !{ OomErr, SemaFail } -> bool {
  ...
}
```

短函数（≤ 3 参数且整行 ≤ 90 列）可以保持单行签名：

```lain
let is_add_op = func(op: BinOp) -> bool {
  return match op {
    Add => true,
    _ => false,
  };
};
```

---

## 3. `match` 与分支结构

### 3.1 多分支 `match` 每条 arm 独占一行
```lain
// Good
match kind {
  Ref(t) => t,
  Mut(t) => t,
  _ => fail_sema(c, SemaErrKind::TypeMismatch, sp),
}
```

### 3.2 不要写笨拙的 `if match ...` 嵌套单行
如果 `match` 用于产生布尔条件，先赋给一个有语义的局部 `let` 或拆成清晰的多行 `match`：

```lain
// Good
let is_ptr: bool = match HirModule::type_at(ref_of(c.hir), ty) {
  Ref(_) | Mut(_) => true,
  _ => false,
};
if is_ptr {
  ...
}
```

### 3.3 警惕嵌套枚举模式
Lain 里 `match opt { Some(Closure) => ... }` 中的 `Closure` 会被当作**新变量绑定**而非枚举变体！需要匹配嵌套枚举时，使用两层 `match`：

```lain
// Good
let is_closure: bool = match ctor_opt {
  Some(bc) => match bc {
    Closure => true,
    _ => false,
  },
  None => false,
};
```

---

## 4. 数据驱动与去样板化

### 4.1 禁止手写长 `if eq(s, "...")` 链
- 固定集合的字符串 → 枚举：定义 `enum(u8)` + `std::enum::from_name(E, s) ?{ M: en::SnakeCase | Exact | IgnoreCase | KebabCase }`。
- 同签名的名称 → 函数分派：放到一个 `module` 里作为唯一事实来源，用 `comptime for d in members_of(Handlers)` 分派。
- **注意**：在 `comptime for` 内，语句级 `if` 会被解析为 `Stmt::ComptimeIf`，应使用表达式级 `let hit: bool = ...; res = if hit { ... } else { res };`。

### 4.2 禁止硬编码 `if idx == 0 ... else if idx == 7` 查表
用常量切片/数组索引代替长 `if/else if` 链：

```lain
// Bad
let tuple_field_name = func(idx: u32) -> Slice(u8) { if idx == 0 { return "0" } else if idx == 1 { return "1" } ... };

// Good
let tuple_field_name = func(idx: u32) -> Slice(u8) {
  if idx < 8 {
    let digits: Slice(u8) = "01234567";
    return make_slice(Slice(u8), digits.ptr + (idx as u64), 1);
  }
  return "_";
};
```

---

## 5. 模块命名与导入卫生

### 5.1 禁止 `_helpers` / `_utils` / `_misc` 垃圾桶模块名
按模块真正拥有的**领域职责**命名，例如：
- `hir_builders.lain`（构造 HIR 节点/切片/指针）
- `ct_reflect.lain`（编译期序列与字段反射）
- `effects_res.lain`（Effect 符号解析与推断）
- `witness.lain`（Sig 一致性与 Witness 搜索）

### 5.2 精简 `use import(...)`
- 只导入本文件实际用到的符号（改动后可用 `.\build\lainimports.exe <file> --check` 验证）。
- 过长的 `use import(...)::{ ... }` 适度换行，避免超过 120 列的单行导入墙。

---

## 6. 重构纪律

- **风格重构不改语义**：不改变函数名、参数顺序、返回类型、错误码或控制流语义。
- **保持 C ABI 稳定**：间接回调（如 `Ctx.check_expr_cb`、`resolve_type_raw`）继续使用标量 `u32` 参数/返回值，不要通过 `FnPtr` 按值返回结构体。
- **禁止并发跑全量构建**：并行修改不同文件的 worker 不要各自运行 `build_runner.exe`，由协调者在全部完成后统一运行 `.\build\build_runner.exe --verify`（要求 `stage2.c == stage3.c`）。
- **每份代码都按标准写**：哪怕是“顺手拆出来的小函数”，也不要把旧的压行风格原封不动搬进去。
