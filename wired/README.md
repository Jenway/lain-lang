# Wired (Standalone Self-Hosting RVSDG Compiler & MCP Engine)

Wired is completely independent of `lain-lang`. Compiling `wired/bootstrap/wired.c` with any C99 compiler produces a zero-dependency `wired` binary that can verify, compile, and serve its own graph packages (`wired/pkgs/*.wpkg`) over MCP stdio.

## Layout

- `bootstrap/wired.c` — zero-dependency C99 self-hosted compiler seed (581 KB, generated from `pkgs/manifest.wman`)
- `pkgs/manifest.wman` — manifest listing all 6 Wired packages:
  - `pkgs/01_util.wpkg` — regions `100..162`: buffer, token, integer, hex, and table lookup helpers
  - `pkgs/02_loader.wpkg` — regions `200..264`: `WIR1` / `WMAN1` parser and `entry_flag` binder
  - `pkgs/03_verify.wpkg` — regions `300..318`: full RVSDG verifier (all 10 error codes, linear single-use, Kahn cycle check)
  - `pkgs/04_emit_c.wpkg` — regions `400..457`: deterministic C99 emitter (byte-identical fixed point)
  - `pkgs/05_mcp.wpkg` — regions `500..585`: JSON-RPC 2.0 MCP stdio server (`wired_command`)
  - `pkgs/06_main.wpkg` — regions `0..47` (`ENTRY 0`): CLI entry (`--version`, `--help`, `--verify`, `--build --out`, `--mcp`)
- `tests/` — `fib.wpkg` (exit `55`), `neg_cycle.wpkg` (`ERR_CYCLE`), `neg_linear.wpkg` (`ERR_LINEAR`), `neg_type.wpkg` (`ERR_TYPE`)
- `SPEC.md` — `WIR1`/`WMAN1` wire format, opcode table `0..49`, type tags `0..3`, and 5-buffer store ABI

## Cold-Start Build & Fixed-Point Verification

Requires only a C99 compiler (no `lainc`, no `.lain`, no third-party libraries):

```powershell
clang -std=c99 -O2 "-Wl,/STACK:16777216" wired/bootstrap/wired.c -o build/wired.exe
.\build\wired.exe --verify wired/pkgs/manifest.wman
.\build\wired.exe --build wired/pkgs/manifest.wman --out build/wired_next.c
# Confirm exact fixed point:
(Get-FileHash wired/bootstrap/wired.c -Algorithm SHA256).Hash -eq (Get-FileHash build/wired_next.c -Algorithm SHA256).Hash
```

On POSIX (`gcc`/`clang`), omit `"-Wl,/STACK:16777216"`.

## Usage

```powershell
.\build\wired.exe --version
.\build\wired.exe --help
.\build\wired.exe --verify wired/tests/fib.wpkg
.\build\wired.exe --build wired/tests/fib.wpkg --out build/fib.c
clang -std=c99 -O2 "-Wl,/STACK:16777216" build/fib.c -o build/fib.exe
.\build\fib.exe  # exit code 55
.\build\wired.exe --mcp
```

Supported MCP `wired_command` ops: `catalog`, `load_pkg`, `verify`, `inspect`, `emit_c99`, `quit`.
