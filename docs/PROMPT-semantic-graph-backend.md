# Handoff Prompt: 实现 Lain-Lang 语义图/数据库 Backend 与基于图的代码治理（Phase G1–G3）

> **用途**：直接将以下正文作为完整任务指令喂给下一轮 Agent，用于无缝接力实现 `docs/04-semantic-graph-backend.md`。

---

你正在 `d:\codeFiles\lain-lang` 仓库中工作。请严格遵守 `AGENTS.md`（先读相关文档）以及项目内 `.agents/skills/lain-compiler-dev/SKILL.md` 的自举验证规范。

## 一、背景与任务总目标

先阅读 `docs/04-semantic-graph-backend.md` 与 `tools/lainaudit.lain`（已编译为 `build/lainaudit.exe`）。
此前我们用 `build/lainaudit.exe src` 对编译器源码做 AST 级体检，已暴露出明确的结构性病灶：
- **上帝对象 `Ctx` 导致隐式状态耦合**：
  - `src/frontend/lower/emit.lain`：`c.pb` 被 56 个函数读写、`c.hir` 被 34 个函数读写；
  - `src/frontend/sema/checker.lain`（1888 行 / 74 函数 / 689 分支）：`c.hir` 被 43 个函数读写、`c.locals` 被 16 个函数读写；`check_lambda` 触碰 20 个 `c.*` 字段、`build_generic_fn` 触碰 13 个、`check_expr_as` 触碰 12 个；
  - `src/frontend/sema/types.lain`：`c.hir` 被 30 个函数读写、`c.type_params` 被 12 个函数读写、`c.tid_buf` / `c.cur_mod` 各 10 个函数；
- **巨型函数热点**：`x64.lain:emit_proc_x64`（597 行 / 144 分支）、`vm/engine.lain:step_loop`（376 行 / 99 分支）、`c99.lain:emit_inst`（328 行 / 82 分支）、`mem2reg.lain:mem2reg_proc_with_scratch`（262 行 / 77 分支）、`intrinsics.lain:dispatch_intrinsic`（256 行 / 154 分支）；
- **纯前端 `read + parse` 工具的局限**：未经过 `expand` 无法解析使用 `f"..."` 宏的文件（`c99.lain`、`cli.lain`、`macros.lain`），也无法看到泛型实例化、Witness 解析、`!{ Effects }` 传播和准确区分字段读写模式。

你的目标是**按 Phase G1 → G2 → G3 顺序**落地语义图 / 数据库后端，并用它驱动编译器重构与门禁建设。

---

## 二、已核实的代码库关键锚点（不要从零盲找）

- **前端 HIR 与上下文**：
  - `src/frontend/sema/hir.lain`：`HirModule`、`HirFn`、`HirStmt`、`HirExpr`、`HirExprKind`、`HirType`
  - `src/frontend/sema/ctx.lain`：`Ctx`、`ModuleDefInfo`、`FnMeta`、`StructInfo`、`EnumInfo`
  - `src/frontend/sema/checker.lain`、`src/frontend/sema/types.lain`、`src/frontend/sema/ownership.lain`、`src/frontend/sema/intrinsics.lain`
- **驱动与管线入口**：
  - `src/driver/cli.lain`：参考 `--emit-lir` / `--emit-lib` 的 CLI 参数解析与分发（`emit_lir_with_report`、`emit_lib_with_report`）
  - `src/driver/pipeline.lain`：主编译管线（`compile_unit_to_ir_ex` 等）；在此处拿到 `Sema` 产出的 `HirModule` + `Ctx`（以及可选的 `Opt` 后 `IrModule`）
  - `src/driver/libcache.lain`：已有模块级缓存基础设施
- **已有后端与工具**：
  - `src/backend/`：现有 `c99.lain`、`x64.lain`、`llvm.lain`、`llvm_ffi.lain`
  - `tools/lain.lain`（`build/lain.exe`）、`tools/lainfmt.lain`（`build/lainfmt.exe`）、`tools/laintok.lain`（`build/laintok.exe`）、`tools/lainaudit.lain`（`build/lainaudit.exe`）
- **编码与格式化规范**：
  - 遵循 `.lainfmt`：4 空格缩进、严格 K&R 花括号、`column_limit = 100`、`BinPackParameters = false`；不要用压行或超短无意义变量名。

---

## 三、不可妥协的架构约束

1. **主数据源必须取自 `Sema`（`HirModule + Ctx`），在 `Lower` 和 `Opt` 之前**：
   - `Opt`（`inline`、`icf`、`mem2reg`、`prop`、`reach`）会内联函数、合并相同函数、将结构体字段标量替换进寄存器、裁剪死函数。
   - 因此 `defs`、`calls`、`field_access`、`type_refs`、`effects`、`caps`、`spans` **必须**直接从 `Opt` 前的 `HirModule + Ctx` 提取；
   - 仅当用户同时传入 `--opt` 时，才把优化后 `IrModule` 的 `opt_ir_insts` 和 `is_pruned` 作为补充指标回填到 `defs`。
2. **零外部 C 依赖**：
   - `src/backend/graph.lain` 只输出纯文本 **`.sql`（事务建表 + `INSERT`，可用 `sqlite3` 直接导入）** 和 **`.jsonl`（每行一个 JSON 对象，供 `lain query` 直接零依赖流式解析）**。绝不在 `lainc` 自举链中引入 `libsqlite3` 或第三方 C 库。
3. **不消灭 `.lain` 文本源码**：
   - `.lain` 文本依然是 Git 唯一真相源，语义图 / 数据库是编译器的派生投影视图。
4. **保持性能与自举不动点**：
   - 正常编译路径（不带 `--emit-db` / `--emit-graph`）的耗时不能出现明显退化（当前基线 `.\build\lainc.exe src/driver/cli.lain --opt --bench` 约为 `826–901 ms`）。

---

## 四、分阶段实施蓝图

### Phase G1：实现 `src/backend/graph.lain` 与 CLI 接入
1. 在 `src/backend/graph.lain` 实现语义图导出器：
   - **4 类输出记录**：
     - `defs`: `{ id, name, kind, mod_path, file, start_line, end_line, sig, effects, caps, content_hash, branches, opt_ir_insts, is_pruned }`
     - `calls`: `{ caller_id, callee_id, line, is_generic_inst }`
     - `field_access`: `{ fn_id, struct_id, struct_name, field_name, mode("read"|"write"), line }`
     - `type_refs`: `{ fn_id, type_id, type_name, role("param"|"ret"|"local"|"cast") }`
     - `subtrees`: `{ fn_id, node_kind, node_count, struct_hash, norm_hash, start_line, end_line }`（用于克隆检测；见下方说明）
   - **字段读写精确判定**：遍历 `HirStmt::Assign` 目标左侧链条识别 `write`，其余 `HirExprKind::Field` 识别为 `read`（同时穿透 `Deref` / `Mut` / `Ref`）。
   - **`content_hash`**：对函数体 HIR 结构 + 依赖定义哈希做 64-bit FNV-1a / SipHash（标准库已有 `std/hash` 可参考或复用简单确定性 64-bit hash），为 Phase G4 的定义级缓存铺路。
   - **`subtrees`（克隆检测数据）**：
     - 对每个 HIR 节点自底向上计算 Merkle 哈希 `H(kind, 归一化叶子, 子节点哈希...)`，得到 `struct_hash`；对局部标识符按首次出现顺序编号后再哈希，得到 `norm_hash`；
     - 只为节点数不小于 30 的子树，以及每个 `Block` 内连续 3 到 8 条语句的滑动窗口生成记录；
     - 在宏展开前或泛型实例化前的 HIR 上计算，或按来源 `Span` 去重，避免把 `derive_eq`、泛型单态化等合法生成代码当成重复；
     - 不做 Type-4（语义等价）检测。
   - 支持两种输出格式：`emit_sql(...)`（`--emit-db <file.sql>`）与 `emit_jsonl(...)`（`--emit-graph <file.jsonl>`）。
2. 在 `src/driver/pipeline.lain` 和 `src/driver/cli.lain` 中接入：
   - 新增 `--emit-db <file.sql>` 与 `--emit-graph <file.jsonl>`；
   - 不带 `--opt` 时直接跳过 `Lower` / `Opt` / `C99`，在 `Sema` 完成后立刻发射图文件并退出，保证导出极快。
3. **Phase G1 验收**：
   - `.\build\build_runner.exe --verify` 通过（`stage2.c == stage3.c`）；
   - 运行 `.\build\lainc.exe src/driver/cli.lain --emit-graph build/lainc.jsonl` 与 `--emit-db build/lainc.sql`，确认全量覆盖 `src/` + `std/`（包含 `c99.lain`、`cli.lain`、`macros.lain`）且无报错。

### Phase G2：在 `tools/lain.lain` 实现 `lain query`（人机双用）
在 `tools/lain.lain` 中增加 `query` 子命令，直接读取 `.jsonl`（如找不到可自动调用 `lainc --emit-graph` 生成到临时/缓存路径）：
1. `lain query hotspots [--file <name>]`：输出精确的 `field_access(read/write)` 聚类矩阵，指出哪个 `Ctx` 字段把哪些函数粘在一起；
2. `lain query slice --type <T>` / `--effect <E>` / `--cap <LINEAR|...>`：按关注点切片，列出所有命中的函数签名与 `file:start_line-end_line`（取代人工通读 1900 行大文件）；
3. `lain query callers <sym>` / `lain query deps <sym>` / `lain query impact <sym>`：输出紧凑 JSON，供 Coding Agent 在改代码前 1 次调用拿全精确上下文；
4. `lain query clones [--min-nodes 30] [--min-count 2] [--similar 0.7]`：基于 `subtrees` 表输出重复代码块。Type-1 用 `struct_hash` 分组，Type-2 用 `norm_hash` 分组，Type-3 用子树哈希集合的 Jaccard 相似度（或 MinHash）。每组输出出现次数、各处 `file:start_line-end_line` 与归属函数，并附修复提示；输出仅为候选，需人工判断。先对 `checker.lain`、`emit.lain` 跑一遍，找出可合并的相似分支；
5. `lain query check-arch`：检查架构门禁（见 Phase G3），返回非零退出码供 CI / 本地校验。

### Phase G3：以图驱动重构 `Ctx` 与 `checker.lain` / `emit.lain` + 门禁固化
1. 先跑 `lain query hotspots` 和 `lain query slice`，用真实读写矩阵制定 `Ctx` 拆解方案（切分只读视图与独立可变子状态，例如 `ScopeEnv`、`TypeInterner`、`GenericCache`、`HirBuilder`，明确每个函数只拿需要的 `Ref(...)` 或小 `Mut(...)`）。
2. 拆解 `checker.lain` 中最重的几个聚合点（按语义规则归类到独立小模块，如 `generic.lain`、`lambda.lain`、`pattern.lain` 等），同时保持每个新文件格式整洁、职责单一。
3. 在 `lain query check-arch` 中固化架构预算（示例阈值，按实际微调）：
   - 禁止逆向跨层调用（如 `frontend::ast` 不能调用 `frontend::sema`，`sema::types` 不能反向调用 `sema::checker`）；
   - 函数复杂度预算（`branches`、`field_access` 触碰不同字段数、`lines` 预警/阻断）。

---

## 五、每阶段必跑的验证清单（缺一不可）

每次修改 `src/` 或 `std/` 后，必须执行并确认全部通过：
1. **自举不动点 + 刷新冷启动镜像**：
   ```powershell
   .\build\build_runner.exe --verify --lir
   Copy-Item build\lainc_stage2.exe build\lainc.exe -Force
   ```
2. **模拟 Linux CI 冷启动（防止 `lainvm` 踩坑）**：
   ```powershell
   clang -O3 bootstrap/lainvm.c -o build/lainvm.exe
   .\build\lainvm.exe bootstrap/lainc.lir src/driver/cli.lain --target linux --out build/_ci_test.c
   Remove-Item build/_ci_test.c -ErrorAction SilentlyContinue
   ```
3. **编译速度基准（确保无明显退化）**：
   ```powershell
   .\build\lainc.exe src/driver/cli.lain --opt --bench --out build/_b.c
   Remove-Item build/_b.c -ErrorAction SilentlyContinue
   ```
4. **单元测试与新功能端到端验证**：
   - 运行 `.\build\build_runner.exe --test`；
   - 测试 `--emit-graph` / `--emit-db`（带 `--opt` 与不带 `--opt` 两种模式）、`sqlite3` 导入校验（如本机无 `sqlite3` 可用结构校验测试）、以及 `lain query` 全部子命令。

开始前请先简短阅读 `docs/04-semantic-graph-backend.md`、`src/driver/pipeline.lain` 和 `src/frontend/sema/hir.lain`，建立好 `update_steps` 后直接推进 Phase G1。
