# Wired (Standalone Self-Hosting & Self-Iterating RVSDG Compiler)

Wired is completely independent of `lain-lang`. It ships both a deterministic C99 backend (`04_emit_c.wpkg`) and a native Windows x86_64 PE32+ backend (`08_emit_pe_x64.wpkg`, importing only 11 functions from `kernel32.dll`), plus a live transactional read/write MCP server (`05_mcp.wpkg`) backed by an in-graph editor and serializer (`07_edit.wpkg`).

Once bootstrapped from `wired/bootstrap/wired.c` (one-time C99 compile), Wired can verify, edit, save, and recompile **itself directly to native `.exe` binaries with zero external compiler, assembler, or linker**.

## Layout

- `bootstrap/wired.c` — zero-dependency C99 self-hosted compiler seed (1.62 MB, generated from `pkgs/manifest.wman`)
- `pkgs/manifest.wman` — manifest listing all 8 Wired packages (1012 regions total):
  - `pkgs/01_util.wpkg` — 63 regions (`100..162`): buffer, token, integer, hex, and table lookup helpers
  - `pkgs/02_loader.wpkg` — 75 regions (`200..274`): `WIR1` / `WMAN1` parser with optional `M <reg_id> <name>` metadata (`201 load_with_meta`) and legacy wrapper (`200`)
  - `pkgs/03_verify.wpkg` — 19 regions (`300..318`): full RVSDG verifier (all 10 error codes, linear single-use, Kahn cycle check)
  - `pkgs/04_emit_c.wpkg` — 58 regions (`400..457`): deterministic C99 emitter
  - `pkgs/07_edit.wpkg` — 242 regions (`700..941`): JSON inspection, live graph/string mutation, and `WIR1` serializer (`700..711` public)
  - `pkgs/08_emit_pe_x64.wpkg` — 258 regions (`2000..2272`): native Windows x86_64 PE32+ emitter (`2000 emit_pe_x64`, `kernel32.dll`-only)
  - `pkgs/05_mcp.wpkg` — 243 regions (`500..521`, aux `1500..1724`): transactional JSON-RPC 2.0 MCP stdio server (`wired_command`, 22 ops)
  - `pkgs/06_main.wpkg` — 54 regions (`0..53`, `ENTRY 0`): CLI entry (`--version`, `--help`, `--verify`, `--build`, `--build-exe`, `--mcp`)
- `tests/` — `fib.wpkg` (exit `55`), `neg_cycle.wpkg` (`ERR_CYCLE`), `neg_linear.wpkg` (`ERR_LINEAR`), `neg_type.wpkg` (`ERR_TYPE`)
- `SPEC.md` — `WIR1`/`WMAN1` wire format, optional `M` metadata and `meta` buffer, opcode table `0..49`, type tags `0..3`, package ID partitions, and cross-package ABIs

## Cold-Start Build & Fixed-Point Verification

Requires only a C99 compiler once to produce the initial `wired.exe` (no `lainc`, no `.lain`, no third-party libraries):

```powershell
# 1. Cold-start from C99 seed and confirm C99 fixed point
clang -std=c99 -O2 "-Wl,/STACK:16777216" wired/bootstrap/wired.c -o build/wired_c.exe
.\build\wired_c.exe --verify wired/pkgs/manifest.wman
.\build\wired_c.exe --build wired/pkgs/manifest.wman --out build/wired_c_fp.c
# SHA-256: 98C571E5305C30F1492B7472B87AE2E963A593AD8FFCF2B0BDC96025B6B4EDE7

# 2. Emit native PE32+ S1, then self-host S1 -> S2 -> S3 with ZERO external toolchain
.\build\wired_c.exe --build-exe wired/pkgs/manifest.wman --out build/wired_pe_s1.exe
.\build\wired_pe_s1.exe --build-exe wired/pkgs/manifest.wman --out build/wired_pe_s2.exe
.\build\wired_pe_s2.exe --build-exe wired/pkgs/manifest.wman --out build/wired_pe_s3.exe
# Byte-for-byte triple fixed point (674,304 bytes, kernel32.dll-only, 11 imports):
# SHA-256: F5C3E836310B3C76E93578E798C8E029C42CD72408A1CCAC7DAAC50BD738DF68

# 3. Cross-backend equivalence: native PE reproduces C99 bootstrap seed byte-for-byte
.\build\wired_pe_s2.exe --build wired/pkgs/manifest.wman --out build/wired_from_pe.c
# Matches wired/bootstrap/wired.c SHA-256: 98C571E5305C30F1492B7472B87AE2E963A593AD8FFCF2B0BDC96025B6B4EDE7
```

On POSIX (`gcc`/`clang`), omit `"-Wl,/STACK:16777216"` for the C99 backend (`--build-exe` targets Windows x86_64 PE32+).

## Usage

```powershell
.\build\wired_pe_s2.exe --version
.\build\wired_pe_s2.exe --help
.\build\wired_pe_s2.exe --verify wired/tests/fib.wpkg
.\build\wired_pe_s2.exe --build-exe wired/tests/fib.wpkg --out build/fib.exe
.\build\fib.exe  # exit code 55
.\build\wired_pe_s2.exe --build wired/tests/fib.wpkg --out build/fib.c
.\build\wired_pe_s2.exe --mcp
```

## MCP Self-Iteration (`wired_command`, 22 ops)

Over `--mcp` JSON-RPC 2.0 stdio, a running `wired` binary can inspect, transactionally mutate, verify, persist, and recompile its own live graph directly to C99 or native PE32+ `.exe`:

- Read / inspect: `catalog`, `load_pkg`, `list_pkgs`, `list_regions`, `list_strs`, `inspect`, `inspect_region`, `verify`
- Transactions: `tx_begin`, `tx_commit` (verifies before committing), `tx_rollback`
- Edit: `apply_wir1`, `str_set`, `str_delete`, `region_delete`, `set_name`, `set_entry`
- Persist / emit / control: `save_pkg`, `save_all`, `emit_c99`, `emit_exe`, `quit`

Verified pure native zero-`clang` self-iteration: `wired_pe_s2.exe --mcp` mutates `pkg=7, str_id=6` in a transaction, commits (`err_code: 0`), and calls `emit_exe` to produce a runnable native `wired_v5_native.exe` printing `wired 2.1.0-native-self` and passing `--verify wired/pkgs/manifest.wman`.
