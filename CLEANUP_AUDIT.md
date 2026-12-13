# Lain-Lang 架构与人体工学审计清单 (`CLEANUP_AUDIT.md`)

> 基于对 `src/`（`driver/`, `kernel/`, `frontend/`）与 `std/` 的全面扫描，整理出与已标注 `// TODO` 同类的架构错位、重复定义、样板代码与安全隐患，按类别归档并作为清理依据。

---

## 一、语言与编译器人体工学痛点

### 1. `TypeFn` / `Module` 包装样板（`Option(T)` 无法直接作类型）
- **根因**：`std/option.lain` 导出的是 `Opt` 而非 `Self`（或缺少 `Self` 别名），导致所有泛型容器和 API 被迫写 `let opt = option.Option(T); pub let Opt = opt.Opt;` 或 `OptSlice.Opt`。
- **受影响位置**：
  - `std/collections/vec.lain:8-14`（`// TODO im sick of this`）
  - `std/collections/map.lain:6-8`
  - `std/algo.lain:64-66, 254-255`
  - `std/coro.lain:398-401, 496-498`
  - `std/cli.lain:10` & `src/driver/cli.lain:104-167`（大量 `cli::OptSlice.Opt` / `unwrap_or`）
  - `std/fs.lain:6`、`std/os.lain:3`、`std/meta/ast.lain:42`、`std/meta/reflect.lain:56`
  - `src/frontend/syntax/raw_ast.lain:35-62`、`src/frontend/ast/model.lain:136-186`（0 参 `RawAst()` / `AstModule()` TypeFn）
  - `std/collections.lain:5-25`、`std/meta.lain:16-141`、`std/sync.lain:49-63,91-97`、`std/thread.lain:121-126`（纯转发包装模块）

### 2. 枚举（`enum`）缺少静态反射 / 自动字符串映射
- **受影响位置**：
  - `src/kernel/target.lain:28-36`（`parse_os` 手写 `if eq(name, ...)`，已标 `TODO`）
  - `src/kernel/ir/verify.lain:61-74`（`verify_err_kind` 手写 10 分支 `match`）
  - `src/kernel/vm/trap.lain:32-49`（`trap_kind` 手写 14 分支 `match`）
  - `src/frontend/lower/emit.lain:20`（`lower_err_kind`）
  - `src/frontend/sema/ctx.lain:251`（`sema_err_kind`）
  - `src/driver/cli.lain:21-33`（`stage_name` 用裸整数 `1..8` 映射字符串）
  - `std/build.lain:47-97`、`std/log.lain:17-24`、`std/meta/ast.lain:8-36`、`std/json.lain:181-211`

### 3. 手工字符串拼接与 `std/fmt.lain` 缓冲隐患
- **手工拼接样板**：
  - `std/build/text.lain:2-56`（`join2`/`join3`/`join5` 与 `num`，已标 `TODO`）
  - `std/build.lain:349-423`（~30 次 `String::push_slice` 拼接路径与命令，未 `deinit`，已标 `TODO`）
  - `std/build/cc.lain:18-42`、`std/path.lain:183-190`、`std/diag.lain:131-249`、`std/test.lain:25-110`
  - `src/driver/loader.lain:175-194`（`report_unresolved`）、`src/frontend/expand/macros.lain:698-703`、`src/driver/pipeline.lain:399-405`
- **`std/fmt.lain` 底层隐患（`f"..."` 依赖）**：
  - `:32-37`：超出 1024 字节静默截断。
  - `:9-13, 70-80`：固定 16 槽环形静态缓冲 + 非原子索引自增，嵌套/并发或跨 16 次调用后静默覆写。
  - `:39-42`：`str_at` 按字节线性递归，大字符串有爆栈风险（`std/trace.lain:154-207` 存在同类问题）。

---

## 二、架构错位、重复定义与死代码

### 1. 模块边界错位
- `src/kernel/target.lain:6`：`current_src_path` 属于前端/驱动文件路径上下文，不应放在 `kernel`（已标 `TODO`）。
- `src/driver/loader.lain:13-40`：`clone_slice`、`read_all_handle`、`read_all_file` 属于通用 IO/内存工具，不应放在模块加载器（已标 `TODO`）；`:220-371` raw `f"..."` 展开逻辑混在 `loader.lain` 而非 `frontend/expand/`。
- `std/build/meta.lain`：实际做 `.lmeta` AST 依赖提取与接口摘要生成，误命名为 `meta`（已标 `TODO`）。
- `std/build/depgraph.lain` 与 `std/build/incremental.lain`：在 `std/build/` 中直接依赖 `driver::loader` / `IrModule` 等编译器内部模块（`incremental.lain` 甚至未被引用且硬编码旧路径）。
- `src/frontend/expand/macros.lain:279-329`：`compile_ir_clean` 重复实现了完整编译流水线。

### 2. 重复定义与硬编码默认 Target
- `Os` 枚举在 3 处重复定义：`src/kernel/target.lain:12`、`std/target.lain:3`、`std/build.lain:13`（且 `std/build.lain` 用 `MacOS`、缺失 `PortableC99`）。
- 硬编码 `Os::Windows` / `default_os()`：`src/kernel/target.lain:24`、`src/driver/cli.lain:101`、`src/driver/pipeline.lain:379,456`、`src/frontend/sema/ctx.lain:244`、`src/frontend/sema/checker.lain:962,3344`。
- `src/kernel/` 内部重复：`mask_bits` / `sext_bits`（`model.lain`、`opt/prop.lain`、`vm/engine.lain`）；`find_proc`（`model.lain`、`opt/reach.lain`、`vm/sched.lain`）；`is_mangled_export`（`model.lain`、`opt/reach.lain`）。
- `std/` 文件内重复与损坏：
  - `std/algo.lain`：`fill`（`:150`, `:231`）和 `equal`（`:122`, `:237`）各定义两次。
  - `std/json.lain`：`JsonU64`、`JsonI64`、`JsonBool`、`write_struct` 各定义两次。
  - `std/bench.lain:15,29,36`：调用不存在的 `os_nanos()`。
  - `std/fiber.lain:1`：重导出不存在的 `std::coro::Generator`（实际名为 `Gen`）。

### 3. 并发效应与死代码
- `std/coro.lain:11-30`：`Async::spawn` / `join` 将 OS 线程派生塞入 Effect（已标 `TODO`，应由 `std::execution` 结构化并发承担）。
- `std/sched.lain:98-132`：声明了 `Spawn` effect 但 `spawn_work` 从未 `perform`，`run_pool_scope` 也未 `handle`。
- `src/driver/cli.lain:64-72`：重复的死分支 `else if want_lir`；`--incremental` / `--cache-dir` 解析后未使用。
- `src/driver/pipeline.lain:176-177`：`if code == 99999` 死判断。
