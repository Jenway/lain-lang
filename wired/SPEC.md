# Wired Standalone Self-Hosting Specification (`WIR1` / `WMAN1`)

Wired is a standalone, AI-native RVSDG graph compiler, live graph editor, and MCP JSON-RPC engine. It has zero dependency on any external host language or runtime — after a one-time C99 bootstrap compile, its native Windows x86_64 PE32+ backend (`08_emit_pe_x64.wpkg`) and WebAssembly backend (`10_emit_wasm.wpkg`) self-host and cross-compile across all three backends byte-for-byte (with the PE32+ backend importing only 11 functions from `kernel32.dll`).

## 1. File Formats

### 1.1 Manifest (`WMAN1`)
Line-oriented ASCII file. Blank lines and lines starting with `#` are ignored.
```
WMAN1
wired/pkgs/01_util.wpkg
wired/pkgs/02_loader.wpkg
wired/pkgs/03_verify.wpkg
wired/pkgs/04_emit_c.wpkg
wired/pkgs/07_edit.wpkg
wired/pkgs/08_emit_pe_x64.wpkg
wired/pkgs/09_ai_native.wpkg
wired/pkgs/05_mcp.wpkg
wired/pkgs/06_main.wpkg
wired/pkgs/10_emit_wasm.wpkg
```

### 1.2 Package (`WIR1`)
Line-oriented ASCII file. Blank lines and lines starting with `#` are ignored.
- `WIR1` — required header magic (first non-comment, non-blank line).
- `ENTRY <region_id>` — optional; sets entry region (default `0`).
- `M <region_id> <name>` — optional; records an ASCII identifier name for `<region_id>` (metadata tag `1`).
- `P <region_id> <port_csv>` — optional; records port signature documentation for `<region_id>` (metadata tag `5`, e.g. `strs,regs->out`).
- `D <region_id> <summary>` — optional; records a single-line summary doc string for `<region_id>` (metadata tag `6`).
- `T <region_id> <test_reg_id>` — optional; links `<region_id>` to a test region ID (metadata tag `7`).
- `PKG <pkg_idx>` — switches the active owning package index inside `apply_wir1` / `GPATCH1` patches.
- `S <str_id> <byte_len> <hex_bytes>` — string table entry. `<hex_bytes>` is `2 * byte_len` lowercase hex chars, or `-` when `byte_len == 0`.
- `R <region_id> <kind> <num_in> <num_out> <in_ty_0> ... <out_ty_0> ...` — begins a region.
  - `<kind>`: `0` = Root/Callable, `1` = GammaBranch, `2` = ThetaBody.
  - Implicit nodes inside every region:
    - Node `0` = `ENTRY` (0 inputs, `num_in` outputs matching region input types).
    - Node `1` = `EXIT` (`num_out` inputs matching region output types, 0 outputs).
- `N <node_id> <opcode> <imm0> <imm1>` — explicit node. IDs start at `2` and are sequential (`2, 3, ...`).
- `W <src_node> <src_port> <dst_node> <dst_port>` — directed wire connecting an output port to an input port.
- `END` — closes the current `R` region.

### 1.3 Optimistic-Concurrency Patch (`GPATCH1`)
Enables conflict-free parallel edits by multiple AI agents against structural FNV-1a region hashes:
```
GPATCH1
BASE <reg_id> <NEW | 16-hex-fnv1a-hash>
...
WIR1
PKG <pkg_idx>
<M/P/D/T/S/R/N/W/END records (no # comments)>
```
- `BASE <reg_id> NEW` requires `<reg_id>` not to exist; a 16-hex hash requires exact structural match against `3004 region_hash`.
- `3008 merge_patches` / `3009 merge_patch_files` verifies both patches' `BASE` preconditions, rejects overlapping `reg_id`/`str_id` write-sets (`ERR_MERGE_CONFLICT`), applies both inside a rollback-guarded transaction, and runs `301 verify_graph_diag`.
- `PKG <pkg_idx>` may appear multiple times inside the `WIR1` body to patch multiple packages atomically in one `.gpatch`.

## 2. Type Tags
| Tag | Name | Linear? | Notes |
|---:|---|---|---|
| `0` | `i64` | No | 64-bit signed integer stored in `int64_t` |
| `1` | `bool` | No | Boolean stored in `int64_t` (`0` or `1`) |
| `2` | `linear:io` | Yes | Linear I/O capability token (single-use) |
| `3` | `linear:buf` | Yes | Linear heap `WBuf*` handle (single-use, free with `BUF_FREE`) |

Every output port of a linear type (`2` or `3`) must be wired to **exactly one** input port.
Pure ports (`0` or `1`) must also be wired to **exactly one** input port (use explicit `DUP` to fan out or `DROP` to discard).
Every input port must be wired from **exactly one** output port.

## 3. Opcode Table (`0..49`)
| Op | Name | `imm0` | `imm1` | Inputs | Outputs |
|---:|---|---|---|---|---|
| 0 | `ENTRY` | — | — | `()` | `(region_in...)` |
| 1 | `EXIT` | — | — | `(region_out...)` | `()` |
| 2 | `CONST` | signed i64 | 0 | `()` | `(i64)` |
| 3 | `ADD` | 0 | 0 | `(i64, i64)` | `(i64)` |
| 4 | `SUB` | 0 | 0 | `(i64, i64)` | `(i64)` |
| 5 | `MUL` | 0 | 0 | `(i64, i64)` | `(i64)` |
| 6 | `DIV` | 0 | 0 | `(i64, i64)` | `(i64)` |
| 7 | `MOD` | 0 | 0 | `(i64, i64)` | `(i64)` |
| 8 | `BAND` | 0 | 0 | `(i64, i64)` | `(i64)` |
| 9 | `BOR` | 0 | 0 | `(i64, i64)` | `(i64)` |
| 10 | `BXOR` | 0 | 0 | `(i64, i64)` | `(i64)` |
| 11 | `SHL` | 0 | 0 | `(i64, i64)` | `(i64)` |
| 12 | `SHR` | 0 | 0 | `(i64, i64)` | `(i64)` |
| 13 | `EQ` | 0 | 0 | `(i64, i64)` | `(bool)` |
| 14 | `NE` | 0 | 0 | `(i64, i64)` | `(bool)` |
| 15 | `LT` | 0 | 0 | `(i64, i64)` | `(bool)` |
| 16 | `LE` | 0 | 0 | `(i64, i64)` | `(bool)` |
| 17 | `GT` | 0 | 0 | `(i64, i64)` | `(bool)` |
| 18 | `GE` | 0 | 0 | `(i64, i64)` | `(bool)` |
| 19 | `NOT` | 0 | 0 | `(bool)` | `(bool)` |
| 20 | `AND` | 0 | 0 | `(bool, bool)` | `(bool)` |
| 21 | `OR` | 0 | 0 | `(bool, bool)` | `(bool)` |
| 22 | `DUP` | `out_count >= 2` | `ty` (`0` or `1`) | `(ty)` | `(ty * out_count)` |
| 23 | `DROP` | `ty` (`0` or `1`) | 0 | `(ty)` | `()` |
| 24 | `GAMMA` | `then_reg` | `else_reg` | `(bool, then_in...)` | `(then_out...)` |
| 25 | `THETA` | `body_reg` | 0 | `(state_tys...)` | `(state_tys...)` |
| 26 | `CALL` | `target_reg` | 0 | `(target_in...)` | `(target_out...)` |
| 27 | `BUF_ALLOC` | 0 | 0 | `(i64 size)` | `(buf)` |
| 28 | `BUF_LEN` | 0 | 0 | `(buf)` | `(buf, i64)` |
| 29 | `BUF_LOAD` | 0 | 0 | `(buf, i64 idx)` | `(buf, i64)` |
| 30 | `BUF_STORE` | 0 | 0 | `(buf, i64 idx, i64 val)` | `(buf)` |
| 31 | `BUF_PUSH` | 0 | 0 | `(buf, i64 val)` | `(buf)` |
| 32 | `BUF_APPEND_STR` | `str_id` | 0 | `(buf)` | `(buf)` |
| 33 | `BUF_APPEND_I64` | 0 | 0 | `(buf, i64 val)` | `(buf)` |
| 34 | `BUF_FREE` | 0 | 0 | `(buf)` | `()` |
| 35 | `GET_BYTE` | 0 | 0 | `(io)` | `(io, i64)` |
| 36 | `PUT_BYTE` | 0 | 0 | `(io, i64 byte)` | `(io)` |
| 37 | `PUT_BUF` | 0 | 0 | `(io, buf)` | `(io, buf)` |
| 38 | `ARG_COUNT` | 0 | 0 | `(io)` | `(io, i64)` |
| 39 | `ARG_READ` | 0 | 0 | `(io, i64 idx)` | `(io, buf)` |
| 40 | `FILE_READ` | 0 | 0 | `(io, buf path)` | `(io, buf path, buf data, bool ok)` |
| 41 | `FILE_WRITE` | 0 | 0 | `(io, buf path, buf data)` | `(io, buf path, buf data, bool ok)` |
| 42 | `STR_EQ` | `str_id` | 0 | `(buf)` | `(buf, bool)` |
| 43 | `BUF_APPEND_HEX` | 0 | 0 | `(buf, i64 byte)` | `(buf)` |
| 44 | `STR_LEN` | `str_id` | 0 | `()` | `(i64)` |
| 45 | `STR_BYTE` | `str_id` | 0 | `(i64 idx)` | `(i64)` |
| 46 | `BUF_CLEAR` | 0 | 0 | `(buf)` | `(buf)` |
| 47 | `BUF_EQ_BUF` | 0 | 0 | `(buf a, buf b)` | `(buf a, buf b, bool)` |
| 48 | `PRINT_I64` | 0 | 0 | `(io, i64 val)` | `(io)` |
| 49 | `FLUSH_OUT` | 0 | 0 | `(io)` | `(io)` |

Semantics notes:
- `THETA` is a `do-while` loop: `body_reg` inputs must match `state_tys`, `body_reg` outputs must be `[bool, state_tys...]`. Body executes at least once, repeating while `body_out[0] != 0`.
- `GAMMA`: `then_reg` and `else_reg` must have identical input type lists and identical output type lists. If `in[0] != 0`, runs `then_reg`, else `else_reg`.
- `BUF_APPEND_HEX`: appends 2 lowercase hex digits of `byte & 0xFF`.
- `GET_BYTE`: returns `-1` on EOF, else `0..255`.
- `DIV`/`MOD`: signed 64-bit division/remainder; traps on divide by 0 or `INT64_MIN / -1`.
- `SHL`/`SHR`: 64-bit shift masked by `b & 63` (unsigned logical right shift for `SHR`? NO: logical right shift `(int64_t)((uint64_t)a >> (b & 63))`, left shift `(int64_t)((uint64_t)a << (b & 63))`).
- `STR_EQ`: compares `buf` bytes (`len` entries, each `& 0xFF`) against string table entry `str_id`.
- `BUF_EQ_BUF`: compares `buf a` and `buf b` lengths and all `int64_t` elements.

## 4. Verifier Error Codes
| Code | Name | Meaning |
|---:|---|---|
| `0` | `OK` | Valid graph |
| `1` | `ERR_HEADER` | Missing/bad `WIR1` or `WMAN1` header or malformed record |
| `2` | `ERR_DUP_REGION` | Duplicate `region_id` or duplicate `str_id` |
| `3` | `ERR_BAD_REF` | Unknown `region_id`, `str_id`, or `node_id` |
| `4` | `ERR_BAD_OP` | Unknown opcode or invalid immediate (`DUP` count < 2 or linear ty; `DROP` linear ty) |
| `5` | `ERR_PORT_BOUNDS` | Port index out of bounds or missing wire to an input/output port |
| `6` | `ERR_TYPE` | Wired source output type != destination input type |
| `7` | `ERR_LINEAR` | Multiple wires to/from same port (linear or pure) |
| `8` | `ERR_CYCLE` | Directed cycle among nodes inside a region |
| `9` | `ERR_GAMMA_SIG` | `GAMMA` branch signature mismatch |
| `10` | `ERR_THETA_SIG` | `THETA` body signature mismatch |

## 5. Deterministic C99 Codegen Contract
Every valid graph emits one self-contained C99 file:
1. Standard preamble (exact bytes emitted by both Stage-0 and `04_emit_c.wpkg`).
2. `static const uint8_t w_str_<id>[] = { ... };` (for `byte_len == 0`, emit `{ 0 };` and length `0`) sorted by ascending `str_id`.
3. Forward declarations `static void w_reg_<id>(const int64_t *in, int64_t *out);` sorted by ascending `reg_id`.
4. Definitions `static void w_reg_<id>(const int64_t *in, int64_t *out) { ... }` sorted by ascending `reg_id`.
   - Inside each region, nodes are emitted in deterministic Kahn topological order (always picking the ready node with the smallest `node_id`).
   - Node output slots are `int64_t v_<node_id>_<port_idx> = 0;`.
   - `ENTRY` loads `in[p]` into `v_0_<p>`.
   - `EXIT` stores wired sources into `out[p]`.
5. `int main(int argc, char **argv)` setting binary stdin/stdout on `_WIN32`, saving `g_argc`/`g_argv`, calling `w_reg_<entry_id>(in0, out0)`, returning `(int)out0[1]`.

## 6. In-Memory Flat Graph Store Layout (5 Linear `buf` Handles + Optional `meta`)
Passed across `02_loader` -> `03_verify` -> `04_emit_c` / `08_emit_pe_x64`:
1. `strs` (`buf`): sequential records `[str_id, byte_len, b0, ..., b_{len-1}]`.
2. `regs` (`buf`): fixed **10-slot stride** per region:
   `[reg_id, kind, num_in, num_out, ty_off, node_off, node_cnt, wire_off, wire_cnt, entry_flag]`.
   - `ty_off` indexes `tys` (first `num_in` input types, then `num_out` output types).
   - `node_off` indexes `nodes` (in `i64` elements, i.e., `4 * node_index`).
   - `wire_off` indexes `wires` (in `i64` elements, i.e., `4 * wire_index`).
   - `entry_flag`: `1` if region is entry, else `0`.
3. `tys` (`buf`): flat array of type tags (`0..3`).
4. `nodes` (`buf`): fixed **4-slot stride**: `[node_id, opcode, imm0, imm1]`.
5. `wires` (`buf`): fixed **4-slot stride**: `[src_node, src_port, dst_node, dst_port]`.

Optional 6th buffer `meta` (passed across `02_loader` -> `07_edit` -> `09_ai_native` -> `05_mcp`; NOT passed to verifier/backends):
- Sequential tagged records:
  - Tag `1`: `[1, reg_id, name_len, c_0 .. c_{name_len-1}]` (symbolic region name `M`; stride `3 + name_len`).
  - Tag `2`: `[2, pkg_idx, path_len, c_0 .. c_{path_len-1}]` (loaded package path; stride `3 + path_len`).
  - Tag `3`: `[3, reg_id, pkg_idx]` (region ownership; stride `3`).
  - Tag `4`: `[4, str_id, pkg_idx]` (string ownership; stride `3`).
  - Tag `5`: `[5, reg_id, len, c_0 .. c_{len-1}]` (port signature metadata `P`; stride `3 + len`).
  - Tag `6`: `[6, reg_id, len, c_0 .. c_{len-1}]` (summary doc metadata `D`; stride `3 + len`).
  - Tag `7`: `[7, reg_id, test_reg_id]` (test region link `T`; stride `3`).

## 7. WebAssembly Backend ABI (`10_emit_wasm.wpkg`)
- Single exported linear memory `"memory"` (initial 256 pages = 16 MB, growable via `memory.grow`).
- `0x000100..0x00017F`: power-of-2 free-list bucket heads (`k = 0..24`, payload `32 << k` bytes, 8-byte header holding `i32 bucket_k` at `[ptr-8]`; allocations > 512 MB bypass recycling with header `-1`).
- `0x010000..0x10FFFF`: shadow stack (`global 0: $sp`, mutable `i32`, init `0x110000`, grows downward).
- `0x110000..`: active `.rodata` Data segment `0` (omitted if empty), followed by 16-byte-aligned heap (`global 1: $heap_top`, mutable `i32`). `global 2: $g_last_ok` (mutable `i64`) tracks `FILE_READ` status.
- Types `0..12`: all compiled Wired regions share type `8: (i32 $in, i32 $out) -> ()`; `_start` has type `1: () -> i64`.
- Imports `func 0..9` from `"env"`: `trap`, `get_byte`, `put_byte`, `flush_out`, `arg_count`, `arg_len`, `arg_copy`, `file_size`, `file_read_into`, `file_write`.
- Pure-WASM runtime helpers `func 10..31` (22 functions): allocator/free-list, `w_sdiv`/`w_srem`, `WBuf` helpers (with explicit zeroing on `w_buf_alloc` and free on growth in `w_buf_push`), `INT64_MIN`-safe decimal formatting, string/buffer equality, `w_arg_read`, `w_file_read`/`w_file_write`, `w_str_byte`.
- Compiled regions: `func 32..32+reg_cnt-1` in ascending `reg_id` order; locals `0=$in(i32), 1=$out(i32), 2=$frame(i32), 3..=i64`.
- Entry wrapper `_start`: `func 32+reg_cnt`, exported alongside `"memory"`.

## 8. Package ID Partitions & Cross-Package Region Signatures
| Pkg Idx | Package | Regions | Strings |
|---:|---|---|---|
| `0` | `01_util.wpkg` | `100..199` | `100..199` |
| `1` | `02_loader.wpkg` | `200..299` + overflow `1200..1299` | `200..299` |
| `2` | `03_verify.wpkg` | `300..399` | `300..399` |
| `3` | `04_emit_c.wpkg` | `400..499` | `400..499` |
| `4` | `07_edit.wpkg` | `700..1199` | `700..799` |
| `5` | `08_emit_pe_x64.wpkg` | `2000..2999` | `2000..2099` |
| `6` | `09_ai_native.wpkg` | `3000..3999` | `3000..3199` |
| `7` | `05_mcp.wpkg` | `500..599` + aux `1500..1999` (entry `500`) | `500..699` |
| `8` | `06_main.wpkg` | `0..99` (entry `0`) | `0..99` |
| `9` | `10_emit_wasm.wpkg` | `4000..4999` (entry `4000`) | `4000..4099` |

### Frozen Public Regions
- **`01_util.wpkg`**:
  - `100` `find_reg_idx`: `(buf regs, i64 reg_id) -> (buf regs, i64 idx)` (`-1` if not found; slot base = `idx * 10`)
  - `101` `find_str_off`: `(buf strs, i64 str_id) -> (buf strs, i64 off)` (`-1` if not found; `off` points to `str_id`)
  - `102` `buf_copy`: `(buf src) -> (buf src, buf dst)`
  - `103` `buf_append_buf`: `(buf dst, buf src) -> (buf dst, buf src)`
  - `104` `skip_ws_comments`: `(buf data, i64 pos) -> (buf data, i64 new_pos)`
  - `105` `parse_i64_token`: `(buf data, i64 pos) -> (buf data, i64 val, i64 new_pos, bool ok)`
  - `106` `hex_val`: `(i64 ch) -> (i64 val)` (`0..15`, or `-1` if invalid)
  - `107` `read_token`: `(buf data, i64 pos, buf tok) -> (buf data, buf tok, i64 new_pos)`
- **`02_loader.wpkg`**:
  - `200` `load_manifest_or_pkg`: `(io, buf path, buf strs, buf regs, buf tys, buf nodes, buf wires) -> (..., i64 entry_id, bool ok)`
  - `201` `load_with_meta`: `(io, buf path, buf strs, buf regs, buf tys, buf nodes, buf wires, buf meta) -> (..., buf meta, i64 entry_id, bool ok)` (uses `O(1)` open-addressed hash tables + fused `W`/`N` drainer)
  - `209` `parse_ext_meta_decl`: parses `P` (tag `5`), `D` (tag `6`), and `T` (tag `7`) records
- **`03_verify.wpkg`**:
  - `300` `verify_graph`: `(buf strs, buf regs, buf tys, buf nodes, buf wires) -> (..., i64 err_code)` (delegates to `301`)
  - `301` `verify_graph_diag`: `(buf strs, buf regs, buf tys, buf nodes, buf wires) -> (..., i64 err_code, i64 reg_id, i64 node_id, i64 port, i64 expected, i64 actual)` (Shellsort + `O(log N)` bsearch index, per-region signature cache, CSR Kahn FIFO queue, pigeonhole Step C bypass, guarded `313`)
- **`04_emit_c.wpkg`**:
  - `400` `emit_c99`: `(buf strs, buf regs, buf tys, buf nodes, buf wires, i64 entry_id, buf out) -> (..., buf out)`
- **`07_edit.wpkg`**:
  - `700..711`, `718` (`sort_i64_pairs`, Shellsort), `725` (`set_region_meta_str`), `726` (`set_region_test`), `727` (`meta_find_str_tag`)
- **`08_emit_pe_x64.wpkg`**:
  - `2000` `emit_pe_x64`: `(buf strs, buf regs, buf tys, buf nodes, buf wires, i64 entry_id, buf out) -> (..., buf out)` (deterministic Windows x86_64 PE32+, `kernel32.dll`-only)
  - `2025` `bsearch_i64`: `(buf sorted, i64 key) -> (buf sorted, i64 idx_or_neg1)`
  - `2026` `load_in_src`: O(1) input-wire source table lookup
- **`09_ai_native.wpkg`**:
  - `3000` `arch_overview_json`, `3001` `query_graph_json`, `3002` `slice_region_json`, `3003` `inspect_structured_json`, `3004` `region_hash` (64-bit FNV-1a), `3005` `fingerprint_json`, `3006` `alloc_ids_json`, `3007` `apply_patch`, `3008` `merge_patches`, `3009` `merge_patch_files`, `3010` `optimize_graph` (via evolved `3031 opt_one_region`: constant fold, trap-safe annihilators, `2^k` strength reduction, `NOT(NOT)`/`NOT(cmp)`, pure `DROP` elimination, `AND`/`OR` constant short-circuit), `3011` `graph_cost_json`, `3022` `append_diag_json`
- **`10_emit_wasm.wpkg`**:
  - `4000` `emit_wasm`: `(buf strs, buf regs, buf tys, buf nodes, buf wires, i64 entry_id, buf out) -> (..., buf out)`
  - `4010` `emit_uleb`, `4011` `emit_sleb`, `4012` `emit_section`, `4020` `emit_wasm_preamble_sections`, `4021` `emit_wasm_rt_bodies`, `4022` `emit_wasm_start_and_data`, `4303` `emit_wasm_region_body`
- **`05_mcp.wpkg`**:
  - `500` `run_mcp_loop`: `(io) -> (io, i64 exit_code)` (`serverInfo.version: "3.0.0"`, 38 `wired_command` ops including AI-native discovery, OCC patching, parallel merge, optimization, cost report, `emit_c99`, `emit_exe`, `emit_wasm`)
- **`06_main.wpkg`**:
  - `0` `main` (entry): `(io) -> (io, i64 exit_code)`
    - `--version` -> prints `wired 3.0.0\n`, returns `0`
    - `--help` -> prints usage, returns `0`
    - `--verify <path>` -> loads & verifies, prints `OK\n` (exit `0`) or `ERR_... (code)\n` (exit `1`)
    - `--build <path> --out <out.c>` -> emits C99 (exit `0` on success)
    - `--build-exe <path> --out <out.exe>` -> emits native Windows x86_64 PE32+ executable via `2000` (exit `0` on success)
    - `--build-wasm <path> --out <out.wasm>` -> emits WebAssembly binary via `4000` (exit `0` on success)
    - `--mcp` -> calls region `500`
