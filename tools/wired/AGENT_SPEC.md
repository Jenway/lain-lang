# WiredLang Agent Spec

## Library and entry binaries

Wired is split into one Lain-Lang library and separate entry binaries:

- tools/wired/lib/ — libwired Lain library. store.lain defines graph storage and
  transactions; verify.lain defines wire checks, linear checks, cycle checks,
  commit validation and effect bubbling; lower.lain lowers committed regions to
  LAINIR, verifies through src/kernel/ir/verify.lain and emits C99 through
  src/backend/c99.lain; reduce.lain runs committed regions on the Lain VM;
  pkg.lain handles topology serialization, the wired.pack archive and package
  listing; api.lain exports the public wired_* command API; lib.lain is the
  library wrapper.
- tools/wired/frontend/sexpr/ — external S-expression syntax, macro expansion,
  macro package helpers and the sexpr command executor. This frontend depends on
  libwired; libwired never imports S-expression code.
- tools/wired/frontend/commands.lain — primitive JSON command executor used by
  the MCP entry. It exposes region, transaction, node, port, wire, splice,
  inspect, emit_c99, reduce and package operations without any S-expression
  evaluator.
- tools/wired/entries/cli.lain — wired_cli standalone graph library demo and
  self-test.
- tools/wired/entries/mcp.lain — wired_mcp Model Context Protocol JSON-RPC
  stdio server exposing tool wired_command backed by the primitive command
  executor.
- tools/wired/entries/sexpr.lain — wired_sexpr NDJSON RPC entry with S-expression
  evaluation, macros and all self-test suites.

Build the library and entries from the repository root:

    ./build/lainc_stage2.exe tools/wired/lib/lib.lain --emit-lib build/libwired --opt
    ./build/lainc_stage2.exe tools/wired/entries/cli.lain --pkg wired=tools/wired/lib --use-lib build/libwired.lmeta --opt --out build/wired_cli.c
    clang -std=c99 -O2 "-Wl,/STACK:16777216" build/wired_cli.c build/libwired.a -o build/wired_cli.exe
    ./build/lainc_stage2.exe tools/wired/entries/mcp.lain --pkg wired=tools/wired/lib --use-lib build/libwired.lmeta --out build/wired_mcp.c
    clang -std=c99 -O2 "-Wl,/STACK:16777216" build/wired_mcp.c build/libwired.a -o build/wired_mcp.exe
    ./build/lainc_stage2.exe tools/wired/entries/sexpr.lain --pkg wired=tools/wired/lib --use-lib build/libwired.lmeta --opt --out build/wired_sexpr.c
    clang -std=c99 -O2 "-Wl,/STACK:16777216" build/wired_sexpr.c build/libwired.a -o build/wired_sexpr.exe

Public library API in tools/wired/lib/api.lain: wired_new, wired_drop,
wired_region_new, wired_tx_begin, wired_tx_rollback, wired_tx_commit,
wired_add_node, wired_add_port, wired_wire, wired_region_effects,
wired_emit_c99, wired_reduce. Package functions in tools/wired/lib/pkg.lain:
pkg_init_dir, pkg_publish_topology_gate, pkg_publish_topology,
pkg_load_topology_into, pkg_publish_blob, pkg_load_blob, pkg_pack_dir,
pkg_list_response. Entry binaries handle command-line arguments and file paths;
library packages exchange byte payloads.

## MCP entry transport (wired_mcp)
- One JSON-RPC object per line over stdin/stdout.
- Supports initialize, notifications/initialized, notifications/cancelled,
  ping, tools/list, and tools/call.
- tools/list exposes tool wired_command with an input object using the primitive
  command schema below (without eval_sexpr or macro operations).
- tools/call returns the command JSON response in content[0].text.
- Run modes: --self-test | --version. Missing or malformed stdin lines return
  JSON-RPC errors -32700 and unknown methods return -32601.

## S-expression entry transport (wired_sexpr)
- One JSON object per line over stdin/stdout (NDJSON).
- Session state is in memory: store graph, macro env, package dir.
- Every request has "op". Responses are {"ok":true,...} or {"ok":false,"err":"ERR_*",...}.
- Run modes: --self-test | --rpc-test | --sexpr-test | --v4-test | --v5-test | --v6-test | --v65-test | --v68-test | --v69-test | --v70-test | --stdio

## NDJSON ops
- eval_sexpr {"src":"<sexpr>"} -> region_id/required_effects, or macro/type result.
- inspect {"region":id|"region_name":"x","depth":n} -> nodes/ports/wires/effects JSON;
  node_count is global, region_node_count/subtree_node_count/subregion_count/port_count/wire_count are region stats.
- region_new {"inputs":[type...],"outputs":[type...],"parent":id,"name":"..."} -> region_id.
- tx_begin {"region":id} | tx_commit {"region":id} | tx_rollback
- add_node {"region":id,"kind":...}:
  const_i64 value; prim prim=<add|sub|mul|div|mod|eq|ne|le|ge|lt|bit_and|bit_or|bit_xor|shl|shr|print_i64>;
  dup ty/outs; drop ty; gamma captures/outputs; theta states; perform eff_bit;
  struct/enum nodes; call_region target/mask.
- wire {"region":id,"src":port,"dst":port} -> checks polarity/type/occupancy/linear/cycle.
- splice {"region":id,"wire_id":w,"node_id":n,"in_port":p,"out_port":q} hot-insert node.
- reduce {"region":id|"region_name":"x","fuel":n} -> outputs:[i64...], fuel_used, stdout_hex.
  Runs Lain-VM; dynamic stdout/output capture (no 128B/256-entry cap); traps return ERR_VM_TRAP + trap_code.
- emit_c99 {"region":id|"region_name":"x","out_path":"build/x.c"} -> writes C99 via
  lower -> src/kernel/ir/verify.lain -> src/backend/c99.lain.
- pkg_init {"dir":"build/wired_pkgs"} -> ensure package directory and set session dir.
- pkg_publish {"name":"a/b","region":id|"region_name":"x","fuel_hint":u64,
  "only_if_faster":true,"candidate_fuel":u64}
  -> atomic write to wired.pack when present, otherwise atomic legacy .pkg;
  if only_if_faster and existing fuel_hint>0 and candidate_fuel>=existing then
  returns ok:true, skipped_slower:true, no write.
- pkg_publish_macro {"name":"a/b","macro":"m"} -> atomic single macro package.
- pkg_publish_macro_bundle {"name":"a/b","macros":["m1","m2"]} -> atomic bundle.
- pkg_list -> scans wired.pack plus legacy *.pkg in dir, returns package cards.
- pkg_load {"name":"a/b"} -> loads package from archive or legacy file into session
  (macro auto-load on @name too).
- pkg_pack {"dir":"build/wired_pkgs"} -> atomically compacts all packages into
  wired.pack and removes migrated legacy *.pkg files.
- quit -> {"ok":true,"bye":true}.

## Types
- i64, bool, linear / linear:<n> (linear effect token), linear:buf (linear buffer handle).
- structs/enums: struct Foo (field type)...; enum E (Variant type)...

## S-Expr core syntax
- (region name ((arg type)...) -> ((out type)...) body)
- (let ((x e) ...) body)       pure values auto Dup/Drop by use count.
- (let-values (((a b) e) ...) body)  destructures 1/multi-value bundles.
- (values e1 e2 ...)           builds a bundle; val-at index bundle selects.
- (if cond then else)          Gamma; bundles/linear tokens must match both arms.
- (loop ((s init)...) (while cond) (step next...) result)  prefix loop.
- (do-loop ((s init)...) (while cond) (step next...) result)  cond after body.
- (step-let ((t e)...) (step ...)) shared loop temporaries.
- (match e ((Ctor pat)...) ...) exhaustive enum match -> Gamma chain.
- (call @pkg a b ...) / (call-restricted <mask> @pkg a b ...)  cross-region call.
- (perform <bit_idx> token)    bit index 0..63; effect bitmap sets (1 << bit_idx).
- (print-i64 token value) -> token.
- (put-byte token byte) -> token; emits low 8 bits via putchar.
- (!= a b) (<= a b) (>= a b) -> bool; (and a b) (or a b) -> bool gamma sugar.
- (bit-and a b) (bit-or a b) (bit-xor a b) (shl a b) (shr a b) -> i64
- (buf-alloc size) -> linear:buf handle.
- (buf-store handle idx val) -> new linear:buf handle (consumes old handle).
- (buf-load handle idx) -> bundle [new_handle value] using let-values.
- (buf-free handle) -> void; consumes handle and frees block.

## Buffer contract
- Buffers are heap i64 arrays: magic 16-byte header + size*8 data; 0-based index.
- Linear handle must be used exactly once per step: thread it through let-values.
  buf-load bundle order is (handle value): (let-values (((b v) (buf-load b i))) ...).
  buf-free consumes the handle; bind void result with one dummy var:
  (let-values (((_u) (buf-free b))) body).
- Forgetting buf-free leaves a linear Out dangling -> tx_commit ERR_DANGLING_PORT.
- Reusing a linear handle (dup/drop/second wire/free) -> ERR_LINEAR_VIOLATION or
  ERR_PORT_OCCUPIED; Dup/Drop of LinearState are always rejected.
- Runtime checks: trap_code 20 = negative/too-large alloc or index out of bounds;
  21 = bad/freed buffer magic (double free/runtime corrupt handle); 22 = alloc fail.

## Macros and packages
- (defmacro name (params...) template); built-in -> threading is a macro.
- Static linear count: linear tokens/buffers are never auto Dup/Drop.
- Cross-session reuse: pkg_publish then pkg_load/@name in fresh session.
- Never write .sexpr source files to disk; packages live in build/wired_pkgs as
  legacy *.pkg files or in the wired.pack archive.
- Package publishing is atomic temp-file + replace; listing merges wired.pack
  entries with remaining legacy *.pkg files.

## v0.6.9 optimizer/engine notes
- Gamma output slots are preallocated at proc prologue; Theta+Gamma loops do not leak VM allocas.
- Emitted C99 inserts _WIN32 binary stdout mode (_setmode + _O_BINARY), safe for PPM/binary output.
- Comparisons map directly to LAINIR Ne/Sle/Sge; no compare-plus-not desugaring.
- reduce and inspect support large outputs and region-scoped statistics; emit_c99 verifies via src/kernel/ir/verify.lain.

## Pitfalls
- perform takes bit index (0 -> bitmap 1), call-restricted takes a bitmask.
- call-restricted mask check: callee required_effects & ~mask must be 0.
- Region ids grow as if/match create subregions; prefer region_name when stable.
- C99 runtime functions use fixed stack wrapper with zero-arg entry; use RPC reduce
  or emitted main wrapper consistently.
- Verify before lower: tx_commit rejects dangling ports, effect firewall violations,
  non-committed callees, cycles, and linear violations.

## Self-hosted components, graph core, and visualization

All deliverables under tools/wired/selfhost, tools/wired/graphcore, and tools/wired/viz use Lain-Lang and WiredGraph sources with no JavaScript dependency.

### Self-hosted LAINIR decoder, verifier, and interpreter (tools/wired/selfhost/lainir/)

Durable WiredGraph packages (selfhost/lainir/decode, verify, run, and helpers) are published by harness.lain and tested on real LAINIR02/LAINIR03 programs.

Build and publish:

    ./build/lainc_stage2.exe tools/wired/selfhost/lainir/harness.lain --pkg wired=tools/wired/lib --use-lib build/libwired.lmeta --opt --out build/lainir_harness.c
    clang -std=c99 -O2 "-Wl,/STACK:16777216" build/lainir_harness.c build/libwired.a -o build/lainir_harness.exe
    ./build/lainir_harness.exe --publish

Compile and run sample programs:

    ./build/lainc_stage2.exe tools/wired/selfhost/lainir/tests/sum.lain --emit-lir build/lainir_sum.lir
    ./build/lainc_stage2.exe tools/wired/selfhost/lainir/tests/fact.lain --emit-lir build/lainir_fact.lir
    ./build/lainir_harness.exe --run build/lainir_sum.lir 500
    ./build/lainir_harness.exe --run build/lainir_fact.lir 500

Expected outputs: sum result 55, fact result 720. Cross-check with build/lainvm.exe: sum exits 55, fact exits 208 under POSIX-style modulo-256 shells or 720 as a Windows process exit code.

Limits: source LIR <= 4096 bytes, v3 raw length <= 4096 bytes, string/data blob <= 768 bytes, 64 data segments, 128 procedures, 64 parameters, 256 instructions per procedure, 512 call arguments per procedure, 1024 value slots per procedure, runtime memory 4096 bytes, 2048 runtime slots, call depth 31 plus entry frame. Supported opcodes, error/trap codes, workspace layout, and negative fixtures are in tools/wired/selfhost/lainir/README.md.

### Self-hosted WiredGraph compiler (tools/wired/selfhost/compiler/)

Packages selfhost/wiredc/* compile a small single-procedure Lain subset to real LAINIR02. Build and test:

    mkdir -p build/compiler_test
    ./build/lainc_stage2.exe tools/wired/selfhost/compiler/harness.lain --pkg wired=tools/wired/lib --use-lib build/libwired.lmeta --opt --out build/compiler_test/harness.c
    clang -std=c99 -O2 "-Wl,/STACK:16777216" build/compiler_test/harness.c build/libwired.a -o build/compiler_test/harness.exe
    ./build/compiler_test/harness.exe --publish
    ./build/compiler_test/harness.exe --test

Expected result: RESULT PASS all. Supported subset: one let main = func() -> i64 { ... }; procedure; i64 locals with let and assignment; if/else, while, return; decimal integers, variables, unary minus, parentheses; + - * / %; comparisons == != < > <= >=. Unsupported: additional functions, calls, recursion, globals, other types (bool, structs, enums, strings, arrays), buffers, effects, and printing. Workspace is 16384 cells with source at 8192, at most 512 IR records, and LAINIR02 output at most 256 bytes. Error codes: 0 ok, 1 lex, 2 integer overflow, 3 syntax/parse, 4 unknown symbol, 5 duplicate variable, 6 capacity/output limit; harness setup errors 99 read, 98 eval, 97 reduce parse. Details in tools/wired/selfhost/compiler/README.md.

### Graph core (tools/wired/graphcore/)

WiredGraph sources src/store.wired, src/verify.wired, and src/topo.wired are loaded and published by loader.lain as selfhost/graphcore/{store,verify,topo}. Build and test from a clean build/graphcore_test:

    mkdir -p build/graphcore_test
    ./build/lainc_stage2.exe tools/wired/graphcore/loader.lain --pkg wired=tools/wired/lib --use-lib build/libwired.lmeta --opt --out build/graphcore_test/loader.c
    clang -std=c99 -O2 "-Wl,/STACK:16777216" build/graphcore_test/loader.c build/libwired.a -o build/graphcore_test/loader.exe
    ./build/graphcore_test/loader.exe
    ./build/lainc_stage2.exe tools/wired/graphcore/harness.lain --pkg wired=tools/wired/lib --use-lib build/libwired.lmeta --opt --out build/graphcore_test/harness.c
    clang -std=c99 -O2 "-Wl,/STACK:16777216" build/graphcore_test/harness.c build/libwired.a -o build/graphcore_test/harness.exe
    ./build/graphcore_test/harness.exe

Expected result: loader prints PUBLISHED three times; harness prints ALL PASS (27 checks). Limits: fixed capacities <= 8 ports/wires/nodes in verify, <= 8 edges/ports per call, per-invocation linear:buf arena, unicast occupancy per node, no cross-call arena state, no effect firewall or cross-region committed-target checks in the graphcore verify fixture subset. Error codes 0 ERR_OK through 9 ERR_DANGLING_PORT plus 12 ERR_CAPACITY. Details in tools/wired/graphcore/README.md.

### Visualization (tools/wired/viz/)

viz_gen.lain is a Lain-Lang static atlas generator reading demo_graph.json (or another exported graph JSON) and writing HTML/CSS/SVG pages under build/wired_viz. Build and run:

    ./build/lainc_stage2.exe tools/wired/viz/viz_gen.lain --opt --out build/wired_viz_gen.c
    clang -std=c99 -O2 "-Wl,/STACK:16777216" build/wired_viz_gen.c -o build/wired_viz_gen.exe
    ./build/wired_viz_gen.exe --in tools/wired/viz/demo_graph.json --out build/wired_viz

Expected result: 11 regions, 11 region pages plus index.html and styles.css, 63 nodes, 84 wires, 168 ports. Output contains no script elements, no JavaScript file references, and no javascript: URLs. Limits: static snapshot only; no client-side pan/zoom, drag repositioning, search/filter, keyboard camera control, minimap, animation, SSE stream, live evaluation/editing, or stale page cleanup. Details in tools/wired/viz/README.md.

### Package archive

A package directory can contain wired.pack with a checksummed footer index; pkg_pack migrates legacy *.pkg into the archive and removes them, while legacy packages remain readable. Verification: ./build/wired_sexpr.exe --v70-test. Details: tools/wired/PKG_ARCHIVE.md.
