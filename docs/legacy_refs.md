# Legacy `src/` Reference Implementations

Archived design notes and algorithms extracted from the legacy `src/` compiler before its removal in favor of `driver/` + `frontend/` + `kernel/`.

---

## 1. `f"..."` String Interpolation (`src/syntax/expand.lain`)

### Overview
`f"..."` is desugared at syntax-expansion time into nested `std::fmt::f_step` calls (`FmtStr` / `Formattable`), with compile-time diagnostics on malformed slots.

### Algorithm
1. **Detect**: Match adjacent tokens `Ident("f")` followed by `StrLit`.
2. **Segment splitting (`split`)**:
   - Scan bytes between the outer quotes (`1 .. n - 1`).
   - Skip escaped characters (`\` + next byte).
   - On `{` (`123`):
     - Emit preceding literal bytes as a literal segment (`kind = 0`).
     - Find matching `}` (`close_of`, tracking nested `{` / `}`).
     - Fail-fast if unclosed (`close >= n`) or empty (`close == i + 1`).
     - Emit `{...}` inner range as an expression slot segment (`kind = 1`).
   - Cap segments (e.g. 64 segments / 12 slots) or use dynamic `Vec`.
3. **Zero-slot fast path**:
   - If `ns == 0`, emit a plain string literal (no `std::fmt` call).
4. **Slot parsing & folding (`parse_slots` + `fold_segs`)**:
   - Parse each slot expression snippet `(slot_expr)`.
   - Fold `(head_lit, slot_expr, tail_lit)` left-to-right via `std::fmt::f_step(head, expr, tail)`, chaining previous formatted `Slice(u8)` as the next `head`.
   - Note: `std::fmt::fmt_begin()` uses a 16-slot static 256-byte ring buffer, so `f"..."` results are temporary slices and must not outlive 16 subsequent `f"..."` evaluations (or be returned across long-lived structures without copying).

> Note: Before `std::fmt` is used by `frontend/`, `std/fmt.lain` (`f_step` with `?{ T: Type, w: Formattable }`) needs implicit `sig` parameter resolution in `frontend/sema/types.lain`.

---

## 2. `--split-c <prefix>` Multi-File C99 Emission (`src/driver/host_rt.lain`, `src/backend/c99/module.lain`)

### Overview
Splits large single-file C99 output into multiple `.c`/`.h` translation units plus a `@manifest.txt` response file so `clang -std=c99 -O2 -flto -fuse-ld=lld @<prefix>_manifest.txt` can compile and link without hitting single-TU optimizer limits.

### Output Layout
Given `--split-c <prefix>` and batch size `step` (default `400` procedures per part):

1. **`<prefix>_shared.h`**:
   - Include guard `#ifndef LAIN_SPLIT_C_<fnv1a(prefix)>`.
   - Shared C99 preamble (headers, runtime helpers, `static inline` extern wrappers).
   - `extern` declarations for all IR data blobs (`split_data_externs`).
   - Forward declarations for all reachable procedures (`emit_reachable_proc_decls`).
2. **`<prefix>_data.c`**:
   - `#include "<base>_shared.h"`
   - Definitions of all IR data blobs (`split_data_defs`).
3. **`<prefix>_part_<k>.c`** (for `lo = 0, step, 2*step, ... < proc_count`):
   - `#include "<base>_shared.h"`
   - Procedure bodies for reachable procedures in `[lo, lo + step)`.
4. **`<prefix>_main.c`**:
   - `#include "<base>_shared.h"`
   - Main-only globals (`emit_split_main_globals`, e.g. `_eff_state` if not in `_data.c`) and C `main()` wrapper calling the entry procedure (`emit_entry_main`).
5. **`<prefix>_manifest.txt`**:
   - Lists `<prefix>_data.c`, `<prefix>_main.c`, and each `<prefix>_part_<k>.c` (one path per line) for `@manifest.txt` linker/compiler invocation.

---

## 3. Identifier Interpolation (`src/comptime/ctfor.lain`)

- Legacy `ctfor` supported `$ident` / `${expr}` style identifier interpolation (`interp_at`, `interp_name`).
- In the new compiler, token-level identifier concatenation is handled in `driver/syntax_macros.lain` via `@concat_ident(...)`.
