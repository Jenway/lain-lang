# Wired (Standalone AI-Native Self-Hosting RVSDG Compiler)

Wired is completely independent of `lain-lang`. It ships **three deterministic self-hosting backends** — C99 (`04_emit_c.wpkg`), native Windows x86_64 PE32+ (`08_emit_pe_x64.wpkg`, importing only 11 functions from `kernel32.dll`), and WebAssembly (`10_emit_wasm.wpkg`, self-hosted with `0` external toolchain) — plus an AI-native graph engine (`09_ai_native.wpkg`) and live transactional MCP server (`05_mcp.wpkg`, 38 ops) for multi-agent parallel editing.

Once bootstrapped from `wired/bootstrap/wired.c` (one-time C99 compile), Wired can discover, slice, patch, merge, optimize, verify, persist, and recompile **itself across C99, native `.exe`, and `.wasm` bit-for-bit**.

## Layout

- `bootstrap/wired.c` — zero-dependency C99 self-hosted compiler seed (`3,111,922` bytes, generated from `pkgs/manifest.wman`)
- `pkgs/manifest.wman` — manifest listing all 10 Wired packages (**2,118 regions** total after dead-region GC):
  - `pkgs/01_util.wpkg` — 84 regions (`100..183`): branchless `THETA` lookup, bitmask whitespace/token/int scanners (`INT64_MIN`-safe)
  - `pkgs/02_loader.wpkg` — 196 regions (`200..1295`), 13 strings (`200..212`): `WIR1`/`WMAN1` parser with `O(1)` open-addressed hash-table duplicate checks, fused `W`/`N` line drainer, and `M`/`P`/`D`/`T` metadata (`201`, `209`)
  - `pkgs/03_verify.wpkg` — 96 regions (`300..399`), 1 string (`300`): `O(log N)` bsearch + signature-cached verifier with CSR Kahn FIFO queue, pigeonhole Step C bypass, and guarded `313 record_err`
  - `pkgs/04_emit_c.wpkg` — 58 regions (`400..457`), 4 strings (`400..403`): deterministic C99 emitter
  - `pkgs/07_edit.wpkg` — 278 regions (`700..977`), 64 strings (`700..763`): JSON inspection, `P`/`D`/`T`/`PKG` mutation, Shellsort (`718`), and `WIR1` serializer
  - `pkgs/08_emit_pe_x64.wpkg` — 322 regions (`2000..2930`), 9 strings (`2000..2008`): evolved PE32+ emitter (`disp8`, `imm`-arith, dead-`CONST` skip, `lastRaxDisp` cache, `RSI/RDI` tight frame, short `GAMMA`/`THETA` jumps, LIFO Kahn, inline `WBuf` ops, 8x-unrolled `append_all`)
  - `pkgs/09_ai_native.wpkg` — 488 regions (`3000..3592`), 102 strings (`3000..3101`): discovery, slicing, FNV-1a hashing, `GPATCH1` OCC patching, parallel merge, evolved multi-round RVSDG optimizer (`3010`/`3031`), cost ranking
  - `pkgs/05_mcp.wpkg` — 328 regions (`500..1804`), 109 strings (`500..608`): transactional JSON-RPC 2.0 MCP stdio server (`serverInfo.version: "3.0.0"`, `wired_command`, 38 ops)
  - `pkgs/06_main.wpkg` — 60 regions (`0..59`, `ENTRY 0`), 25 strings (`0..24`): CLI entry (`--version`, `--help`, `--verify`, `--build`, `--build-exe`, `--build-wasm`, `--mcp`)
  - `pkgs/10_emit_wasm.wpkg` — 208 regions (`4000..4716`), 13 strings (`4000..4042`): deterministic WebAssembly emitter with 6 inlined hot `WBuf`/`STR_BYTE` ops (incl. `BUF_PUSH` fast path)
- `tests/` — `fib.wpkg` (exit `55`), `neg_cycle.wpkg` (`ERR_CYCLE`), `neg_linear.wpkg` (`ERR_LINEAR`), `neg_type.wpkg` (`ERR_TYPE`)
- `SPEC.md` — `WIR1`/`WMAN1`/`GPATCH1` formats, `P`/`D`/`T`/`PKG` metadata, opcode table `0..49`, WASM ABI, package ID partitions, and cross-package ABIs

## AI-Native Mechanisms (4 Pillars)

1. **Semantic Discovery & Slicing**: `arch_overview`, `query_graph` (`name`/`op`/`str`/`io`/`call_graph`), `slice_region` (`forward`/`backward`), `inspect_structured` (topo order + metadata + hash), `alloc_ids`.
2. **Parallel Conflict-Free Editing**: `fingerprint` (64-bit FNV-1a), `GPATCH1` OCC (`patch_apply`/`patch_apply_file`), disjoint write-set parallel merge (`patch_merge_files`, rejects overlapping writes with `ERR_MERGE_CONFLICT`).
3. **Exact Correctness Diagnostics**: `verify_diag` returns structured `{ok, err_code, reg_id, node_id, port, expected, actual}` (and `tx_commit`/`patch_apply`/`emit_*` reject invalid graphs before commit or emit).
4. **Performance & Self-Evolution (2A Arena, 3 Generations)**: `optimize` (`3010`/`3031`) performs constant folding, trap-safe annihilators (`x*0`, `x&0`, `x%1`), `x*2^k -> x<<k` strength reduction, `NOT(NOT(x))` / `NOT(cmp)` folding, dead pure-node `DROP` elimination, and `AND`/`OR` constant short-circuiting; `cost_report` ranks static hotspots. Three generations of multi-AI `GPATCH1` evolution (including a `T1 vs T2` tournament, real `ERR_MERGE_CONFLICT` detection + AI semantic fusion, and dead-region GC pruning 384 orphaned branches) drove:
   - Native PE `--build-exe`: `1,128 ms -> 103 ms` (**10.95x**, beating Clang `-O2`'s `132 ms`) and `1,117,696 B -> 973,824 B` (**-12.87%**)
   - CLI `--verify`: `1,083 ms -> 67 ms` (**16.16x**)
   - WASM `--build-wasm`: `651 ms -> 188 ms` (**3.46x**)
   - Runtime work (`build_exe`): `116.51M -> 5.23M` region calls (**22.28x** fewer), `888.02M -> 62.53M` node visits (**-92.96%**)

## Cold-Start Build & 3-Backend Fixed-Point Verification (`v3.0.0`, Evolved Gen 3 `gen3_gc`, 10 Packages / 2,118 Regions)

```powershell
# 1. Cold-start from C99 seed and confirm C99 fixed point (132 ms)
clang -std=c99 -O2 "-Wl,/STACK:16777216" wired/bootstrap/wired.c -o build/wired_c.exe
.\build\wired_c.exe --verify wired/pkgs/manifest.wman
.\build\wired_c.exe --build wired/pkgs/manifest.wman --out build/wired_c_fp.c
# C99 fixed point (3,111,922 bytes):
# SHA-256: E655C95FC730C011B623A2801476E0EAB8FFC840BF58BA4232DA47E8FD625220

# 2. Native PE32+ triple fixed point with ZERO external toolchain (104 ms / 103 ms median)
.\build\wired_c.exe --build-exe wired/pkgs/manifest.wman --out build/wired_pe_s1.exe
.\build\wired_pe_s1.exe --build-exe wired/pkgs/manifest.wman --out build/wired_pe_s2.exe
.\build\wired_pe_s2.exe --build-exe wired/pkgs/manifest.wman --out build/wired_pe_s3.exe
# PE32+ triple fixed point (973,824 bytes, kernel32.dll-only, 11 imports):
# SHA-256: D55169AF37D9A44C45CCDA1CF3EA6FEAADD539A8828298D536CC05AA09CCCB2C

# 3. WebAssembly self-hosting & cross-backend fixed points (605,037 bytes, 188 ms median)
.\build\wired_pe_s2.exe --build-wasm wired/pkgs/manifest.wman --out build/wired.wasm
# SHA-256: 44490595DE08C2488CB17D8A600F3B57E56423D65CD8191229328C03BBCF65E5
# Running wired.wasm via a minimal Node.js env host (10 imports):
#   --build-wasm wired/pkgs/manifest.wman -> 44490595... (exact match)
#   --build-exe  wired/pkgs/manifest.wman -> D55169AF... (exact match)
#   --build      wired/pkgs/manifest.wman -> E655C95F... (exact match)
```

On POSIX (`gcc`/`clang`), omit `"-Wl,/STACK:16777216"` for the C99 backend (`--build-exe` targets Windows x86_64 PE32+; `--build-wasm` is platform-independent).

## Usage

```powershell
.\build\wired_pe_s2.exe --version
.\build\wired_pe_s2.exe --help
.\build\wired_pe_s2.exe --verify wired/tests/fib.wpkg
.\build\wired_pe_s2.exe --build-exe wired/tests/fib.wpkg --out build/fib.exe
.\build\fib.exe  # exit code 55
.\build\wired_pe_s2.exe --build-wasm wired/tests/fib.wpkg --out build/fib.wasm
.\build\wired_pe_s2.exe --build wired/tests/fib.wpkg --out build/fib.c
.\build\wired_pe_s2.exe --mcp
```

## MCP Self-Iteration (`wired_command`, 38 ops)

Over `--mcp` JSON-RPC 2.0 stdio, a running `wired` binary can inspect, query, slice, merge, optimize, verify, persist, and recompile its live graph directly to C99, native PE32+ `.exe`, or `.wasm`:

- Read / inspect / discover: `catalog`, `load_pkg`, `list_pkgs`, `list_regions`, `list_strs`, `inspect`, `inspect_region`, `verify`, `verify_diag`, `arch_overview`, `query_graph`, `slice_region`, `inspect_structured`, `fingerprint`, `alloc_ids`, `cost_report`
- Transactions & editing: `tx_begin`, `tx_commit`, `tx_rollback`, `apply_wir1`, `str_set`, `str_delete`, `region_delete`, `set_name`, `set_ports`, `set_doc`, `set_test`, `set_entry`
- Parallel merge & optimization: `patch_apply`, `patch_apply_file`, `patch_merge_files`, `optimize`
- Persist / emit / control: `save_pkg`, `save_all`, `emit_c99`, `emit_exe`, `emit_wasm`, `quit`

Multi-AI validation: 3 parallel AI agents authored disjoint slices of `10_emit_wasm.wpkg` (`4010..4042`, `4300..4460`, `4000`+`4700..4716` + `05_mcp`/`06_main` wiring) as `GPATCH1` files, merged cleanly in one pass through `wired_v3_pe_s2.exe --mcp` (`patch_merge_files` + `patch_apply_file`), and achieved bit-exact fixed points across C99, PE32+, and WebAssembly.
