# Lain-Lang 语义图 / 数据库后端与代码治理计划

> **状态**：设计规划（RFC Plan）  
> **目标**：将整个 Lain 代码库直接编译为可查询的**语义图 / 关系数据库（Backend）**，同时解决三大痛点：
> 1. 降低人类 Review 大型编译器模块（如 `checker.lain`、`emit.lain`）的心智开销；
> 2. 为 Coding Agent 提供精确的语义查询接口，取代脆弱的文本搜索与盲读；
> 3. 为后续的架构门禁、自动重构与定义级内容寻址缓存（CAS）打下数据底座。

---

## 一、现状与问题诊断（实测基线）

通过前端 AST 体检工具 `tools/lainaudit.lain` 对 `src/` 扫描，当前编译器组织的核心病灶已经非常明确：

1. **上帝对象 `Ctx` 导致隐式状态耦合**
   - `emit.lain` 中 `c.pb` 被 **56 个函数**直接读写，`c.hir` 被 **34 个函数**读写；
   - `checker.lain`（1888 行 / 74 函数 / 689 分支）中 `c.hir` 被 **43 个函数**读写，`c.locals` 被 **16 个函数**读写；
   - `types.lain` 中 `c.hir` 被 **30 个函数**读写，`c.type_params` 被 **12 个函数**读写；
   - `check_lambda` 单函数直接触碰 **20 个 `c.*` 字段**，`build_generic_fn` 触碰 **13 个**，`check_expr_as` 触碰 **12 个**。
2. **单体巨型函数过重**
   - `x64.lain:emit_proc_x64`（597 行 / 144 分支 / 3069 AST 节点）
   - `vm/engine.lain:step_loop`（376 行 / 99 分支）
   - `c99.lain:emit_inst`（328 行 / 82 分支）
   - `mem2reg.lain:mem2reg_proc_with_scratch`（262 行 / 77 分支）
   - `intrinsics.lain:dispatch_intrinsic`（256 行 / 154 分支）
3. **纯前端分析工具的局限**
   - 仅靠 `read + parse` 无法处理尚未展开的宏语法（如 `f"..."`），也无法解析泛型单态化调用、Witness 分发、`!{ Effects }` 传播和准确区分字段“读/写”。

**结论**：语义分析与图导出必须作为 `lainc` 的**正式 Backend**，直接消费编译管线算完的精确语义。

---

## 二、架构定位：把“语义数据库 / 图”做成 Backend

在 `lainc` 现有流水线中，语义图后端 `src/backend/graph.lain` **直接挂在 `Sema`（`HirModule + Ctx`）之后、`Lower / Opt` 之前**，避免 `inline` / `mem2reg` / `icf` / `reach` 等 IR 优化破坏源码级的调用边、字段读写和未裁剪定义；若同时启用 `--opt`，则仅把优化后的 `IrModule` 作为补充性能指标（`opt_ir_insts`、`is_pruned`）回填到 `defs`：

```text
Source (.lain)
  └─> Expand ─> Parse ─> Sema (HirModule + Ctx) ──┬──> Graph Backend (--emit-db / --emit-graph) [主数据源：保真]
                                                  │
                                                  └──> Lower ─> Opt (IrModule) ──┬──> Code Backends (c99 / x64 / wasm / lir)
                                                                                 └──> (可选) 回填 opt_ir_insts / is_pruned
```

### 为什么放在 `Sema` 之后、`Opt` 之前？
- **100% 源码语义保真**：宏已展开，泛型已实例化，所有调用与字段读写仍保留具名符号与 `Span`，不会被内联消除或降维成字节偏移。
- **零外部 C 依赖交付**：Backend 直接输出标准 **SQL 脚本（`.sql`，可直接 `sqlite3 code.db < code.sql` 导入）** 或 **JSONL（`.jsonl`）**，编译器本身无需链接 `libsqlite3`。
- **更快且零重复解析**：常规 `--emit-db` 无需跑完整 `Opt` 与 C99/x64 发射，直接复用前端与 Sema 结果。

---

## 三、核心数据模型（Schema）

数据库 / 图由 4 张核心关系表构成：

### 1. `defs`（定义节点）
| 字段 | 类型 | 说明 |
| --- | --- | --- |
| `id` | TEXT / INT | 唯一定义 ID（内容哈希或 `HirFnId` / `TypeId`） |
| `name` | TEXT | 符号名 |
| `kind` | TEXT | `fn` / `struct` / `enum` / `module` / `effect` / `context` |
| `mod_path` | TEXT | 所属模块路径（如 `frontend::sema::checker`） |
| `file` | TEXT | 源文件路径 |
| `start_line`, `end_line` | INT | 源码行号范围 |
| `sig` | TEXT | 归一化类型签名（含参数、返回类型） |
| `effects` | TEXT | 显式效应行 `!{ ... }`（空则代表纯/确定性） |
| `caps` | TEXT | 能力位（`COPY`, `LINEAR`, `RELOC`, `ZERO`） |
| `content_hash` | TEXT | AST/HIR 结构哈希（含依赖哈希） |
| `branches`, `ir_insts` | INT | 控制流分支数与优化后 IR 指令数 |

### 2. `calls`（精确调用边）
- `caller_id -> callee_id`
- `is_generic_inst`, `call_site_line`
- 用于影响面分析、扇入/扇出计算、跨层依赖违规检查。

### 3. `field_access`（状态耦合边）
- `fn_id -> struct_id, field_name`
- `mode`: `read` | `write`
- 精确刻画函数对 `Ctx` 等共享状态对象的读写热力，指导结构体拆解与只读化（`Ref` vs `Mut`）。

### 4. `type_refs`（类型与能力切片边）
- `fn_id -> type_id`（`param` | `ret` | `local` | `cast`）
- 用于按概念切片审阅（例如：“列出所有触碰 `CAP_LINEAR` 或 `Opaque` 的函数”）。

### 5. `subtrees`（结构哈希，用于克隆检测）
- `fn_id, node_kind, node_count, struct_hash, norm_hash, start_line, end_line`
- `struct_hash`：自底向上的 Merkle 子树哈希，不做归一化，用于发现 Type-1（完全相同）克隆；
- `norm_hash`：对局部标识符做 α-归一化（按出现顺序编号）、字面量与类型名可选归一化后的哈希，用于发现 Type-2（仅改名）克隆；
- 只对节点数不小于最小阈值（默认 30）的子树，以及 `Block` 内长度 3 到 8 条语句的**滑动窗口**生成记录，避免表过大和琐碎噪音；
- 必须在**宏展开前或泛型实例化前**的 HIR 上计算，或按来源 `Span` 去重，否则 `derive_eq`、泛型单态化等合法生成代码会淹没报告；
- Type-3（近似克隆）由查询层用子树哈希集合的 Jaccard 相似度或 MinHash 计算，默认阈值 0.7；Type-4（语义等价）明确不做。

---

## 四、分阶段实施计划

### Phase G1：图后端核心落地（`src/backend/graph.lain`）
- **交付物**：
  - 新增 `src/backend/graph.lain`，以 `Sema` 产出的 `HirModule` + `Ctx` 为主数据源提取 `defs`、`calls`、`field_access`、`type_refs`、`subtrees`（并在 `--opt` 时可选附带 `IrModule` 的 `opt_ir_insts` / `is_pruned`）；
  - `src/driver/cli.lain` 与 `pipeline.lain` 增加 `--emit-db <out.sql>` 与 `--emit-graph <out.jsonl>`；
  - 在 Sema/Lower 阶段补充保留最小源码行号与字段名索引（不显著增加正常编译耗时）。
- **验收标准**：
  - `.\build\lainc.exe src/driver/cli.lain --emit-db build/lainc.sql` 在 1s 内完成并覆盖全部 `src/` 与 `std/`（包括含 `f"..."` 宏的文件）；
  - `.\build\build_runner.exe --verify` 不动点通过且常规编译速度无退化。

### Phase G2：人类审阅视图与 Agent 查询 CLI（`lain query`）
- **交付物**：
  - 在 `tools/lain.lain` 中增加 `lain query` 子命令（读取 `.jsonl` 或 `.db`）：
    - `lain query hotspots`：输出跨模块 `Ctx` 字段读写矩阵与高耦合簇；
    - `lain query slice --type <T>` / `--effect <E>`：按概念切片列出相关函数签名与行号，取代按大文件硬啃；
    - `lain query callers <sym>` / `lain query impact <sym>`：供 Coding Agent 在修改前获取精确最小上下文（紧凑 JSON）；
    - `lain query clones [--min-nodes 30] [--min-count 2] [--similar 0.7]`：列出重复代码块（Type-1/2 精确，Type-3 近似），每组输出出现次数、各处 `file:start_line-end_line` 与归属函数，并附修复提示（抽成函数、泛型，或改用 `std` 库与宏消除）；输出是候选，需人工判断。
  - 可选：配合 `tools/` 生成单文件交互式 HTML 依赖拓扑图，直观查看模块分层。

### Phase G3：基于图数据重构编译器与 CI 架构门禁
- **重构行动（以图驱动，不盲改）**：
  - 根据 `field_access` 聚类结果，将 `Ctx` 拆解为职责正交的子上下文（如 `HirBuilder`、`ScopeEnv`、`TypeInterner`、`GenericCache`），自然分解 `checker.lain` 与 `emit.lain`；
  - 根据 `branches` / `lines` 热点拆分 `emit_proc_x64`、`step_loop`、`dispatch_intrinsic` 中的巨型 `match`（表驱动 / 独立小模块）。
- **架构门禁（Fitness Functions）**：
  - 在 `tools/` 中基于导出图加入自动化规则检查（可接入 CI）：
    - 禁止逆向跨层调用（如 `types` 不得调用 `checker`，`ast` 不得依赖 `hir`）；
    - 新增函数预算上限（如单函数 `lines <= 120`、`branches <= 40`、`field_access` 触碰字段 `<= 8`）。

### Phase G4：迈向定义级内容寻址缓存（CAS）
- **长期演进**：
  - 复用 `defs.content_hash` 与 `effects`（`!{}` 为空即确定性），与 `src/driver/libcache.lain` 结合；
  - 将“模块级 `.lainlib` 缓存”升级为“**定义级 HIR / IR / 测试结果缓存**”，做到改单函数时签名不变则调用方零重检、确定性测试命中哈希直接跳过。

---

## 五、不做的事（边界约束）
- **不消灭 `.lain` 文本文件**：Git 仓库始终以格式化后的 `.lain` 文本（`lainfmt`）作为唯一人类可读源；数据库/图是编译器的**派生投影视图**，而非源码替代品。
- **不引入重型外部依赖**：`lainc` 自身只输出纯文本 `.sql` / `.jsonl`，不把 SQLite C 源码或重型图库硬塞进编译器自举链里。
