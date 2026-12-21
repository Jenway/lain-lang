# Wired Standalone Self-Hosting Specification (`WIR1` / `WMAN1`)

Wired is a standalone RVSDG graph compiler, live graph editor, and MCP JSON-RPC engine. It has zero dependency on any external host language or runtime — after a one-time C99 bootstrap compile, its native Windows x86_64 PE32+ backend (`08_emit_pe_x64.wpkg`) self-hosts and self-iterates with zero external toolchain (importing only 11 functions from `kernel32.dll`).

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
wired/pkgs/05_mcp.wpkg
wired/pkgs/06_main.wpkg
```

### 1.2 Package (`WIR1`)
Line-oriented ASCII file. Blank lines and lines starting with `#` are ignored.
- `WIR1` — required header magic (first non-comment, non-blank line).
- `ENTRY <region_id>` — optional; sets entry region (default `0`).
- `M <region_id> <name>` — optional; records an ASCII identifier name for `<region_id>` (metadata only, ignored by verifier/codegen).
- `S <str_id> <byte_len> <hex_bytes>` — string table entry. `<hex_bytes>` is `2 * byte_len` lowercase hex chars, or `-` when `byte_len == 0`.
- `R <region_id> <kind> <num_in> <num_out> <in_ty_0> ... <out_ty_0> ...` — begins a region.
  - `<kind>`: `0` = Root/Callable, `1` = GammaBranch, `2` = ThetaBody.
  - Implicit nodes inside every region:
    - Node `0` = `ENTRY` (0 inputs, `num_in` outputs matching region input types).
    - Node `1` = `EXIT` (`num_out` inputs matching region output types, 0 outputs).
- `N <node_id> <opcode> <imm0> <imm1>` — explicit node. IDs start at `2` and are sequential (`2, 3, ...`).
- `W <src_node> <src_port> <dst_node> <dst_port>` — directed wire connecting an output port to an input port.
- `END` — closes the current `R` region.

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

Optional 6th buffer `meta` (passed across `02_loader` -> `07_edit` -> `05_mcp`; NOT passed to verifier/backends):
- Sequential tagged records:
  - Tag `1`: `[1, reg_id, name_len, c_0 .. c_{name_len-1}]` (symbolic region name; stride `3 + name_len`).
  - Tag `2`: `[2, pkg_idx, path_len, c_0 .. c_{path_len-1}]` (loaded package path; stride `3 + path_len`).
  - Tag `3`: `[3, reg_id, pkg_idx]` (region ownership; stride `3`).
  - Tag `4`: `[4, str_id, pkg_idx]` (string ownership; stride `3`).

## 7. Package ID Partitions & Cross-Package Region Signatures
| Package | Regions | Strings |
|---|---|---|
| `06_main.wpkg` | `0..99` (entry `0`) | `0..99` |
| `01_util.wpkg` | `100..199` | `100..199` |
| `02_loader.wpkg` | `200..299` | `200..299` |
| `03_verify.wpkg` | `300..399` | `300..399` |
| `04_emit_c.wpkg` | `400..499` | `400..499` |
| `05_mcp.wpkg` | `500..599` + aux `1500..1999` (entry `500`) | `500..699` |
| `07_edit.wpkg` | `700..999` (public `700..711`) | `700..799` |
| `08_emit_pe_x64.wpkg` | `2000..2999` (entry `2000`) | `2000..2099` |

### Frozen Public Regions
- **`01_util.wpkg`**:
  - `100` `find_reg_idx`: `(buf regs, i64 reg_id) -> (buf regs, i64 idx)` (`-1` if not found; `idx` is region index, byte/slot base = `idx * 10`)
  - `101` `find_str_off`: `(buf strs, i64 str_id) -> (buf strs, i64 off)` (`-1` if not found; `off` points to `str_id`)
  - `102` `buf_copy`: `(buf src) -> (buf src, buf dst)`
  - `103` `buf_append_buf`: `(buf dst, buf src) -> (buf dst, buf src)`
  - `104` `skip_ws_comments`: `(buf data, i64 pos) -> (buf data, i64 new_pos)`
  - `105` `parse_i64_token`: `(buf data, i64 pos) -> (buf data, i64 val, i64 new_pos, bool ok)`
  - `106` `hex_val`: `(i64 ch) -> (i64 val)` (`0..15`, or `-1` if invalid)
  - `107` `read_token`: `(buf data, i64 pos, buf tok) -> (buf data, buf tok, i64 new_pos)`
- **`02_loader.wpkg`**:
  - `200` `load_manifest_or_pkg`: `(io, buf path, buf strs, buf regs, buf tys, buf nodes, buf wires) -> (io, buf path, buf strs, buf regs, buf tys, buf nodes, buf wires, i64 entry_id, bool ok)`
  - `201` `load_with_meta`: `(io, buf path, buf strs, buf regs, buf tys, buf nodes, buf wires, buf meta) -> (io, buf path, buf strs, buf regs, buf tys, buf nodes, buf wires, buf meta, i64 entry_id, bool ok)`
- **`03_verify.wpkg`**:
  - `300` `verify_graph`: `(buf strs, buf regs, buf tys, buf nodes, buf wires) -> (buf strs, buf regs, buf tys, buf nodes, buf wires, i64 err_code)`
- **`04_emit_c.wpkg`**:
  - `400` `emit_c99`: `(buf strs, buf regs, buf tys, buf nodes, buf wires, i64 entry_id, buf out) -> (buf strs, buf regs, buf tys, buf nodes, buf wires, buf out)`
- **`07_edit.wpkg`**:
  - `700..711`: `list_pkgs_json`, `list_regions_json`, `list_strs_json`, `inspect_region_json`, `apply_wir1`, `upsert_str_bytes`, `delete_region`, `delete_str`, `serialize_pkg`, `save_all_pkgs`, `set_region_name`, `set_entry_reg`
- **`08_emit_pe_x64.wpkg`**:
  - `2000` `emit_pe_x64`: `(buf strs, buf regs, buf tys, buf nodes, buf wires, i64 entry_id, buf out) -> (buf strs, buf regs, buf tys, buf nodes, buf wires, buf out)` (emits deterministic Windows x86_64 PE32+ executable importing only `kernel32.dll`)
- **`05_mcp.wpkg`**:
  - `500` `run_mcp_loop`: `(io) -> (io, i64 exit_code)` (22 `wired_command` ops including transactional edits, `save_pkg`, `save_all`, `emit_c99`, `emit_exe`)
- **`06_main.wpkg`**:
  - `0` `main` (entry): `(io) -> (io, i64 exit_code)`
    - `--version` -> prints `wired 2.0.0\n`, returns `0`
    - `--help` -> prints usage, returns `0`
    - `--verify <path>` -> loads & verifies, prints `OK\n` (exit `0`) or `ERR_... (code)\n` (exit `1`)
    - `--build <path> --out <out.c>` -> loads, verifies, emits C99, writes `<out.c>` (exit `0` on success)
    - `--build-exe <path> --out <out.exe>` -> loads, verifies, emits native Windows x86_64 PE32+ executable via `2000`, writes `<out.exe>` (exit `0` on success)
    - `--mcp` -> calls region `500`
