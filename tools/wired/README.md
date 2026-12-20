# Wired

Wired is a Lain-Lang graph engine library with separate CLI, MCP, and
S-expression entry binaries.

## Layout

- lib/ — libwired Lain library: graph storage and transactions, verification,
  LAINIR lowering and C99 emission, Lain-VM reduction, package serialization and
  archive support, and the public wired_* API in lib/api.lain.
- frontend/sexpr/ — S-expression parser, macro expander, macro package helpers,
  and the S-expression command executor.
- frontend/commands.lain — primitive JSON command executor shared by MCP.
- entries/cli.lain — wired_cli library demo and self-test binary.
- entries/mcp.lain — wired_mcp Model Context Protocol JSON-RPC stdio server.
- entries/sexpr.lain — wired_sexpr NDJSON RPC and self-test binary.
- graphcore/, selfhost/, viz/ — WiredGraph self-host packages, self-hosting
  harnesses, and the static atlas generator.

## Build

Build libwired first, then compile and link each entry against it:

    ./build/lainc_stage2.exe tools/wired/lib/lib.lain --emit-lib build/libwired --opt
    ./build/lainc_stage2.exe tools/wired/entries/cli.lain --pkg wired=tools/wired/lib --use-lib build/libwired.lmeta --opt --out build/wired_cli.c
    clang -std=c99 -O2 "-Wl,/STACK:16777216" build/wired_cli.c build/libwired.a -o build/wired_cli.exe
    ./build/lainc_stage2.exe tools/wired/entries/mcp.lain --pkg wired=tools/wired/lib --use-lib build/libwired.lmeta --out build/wired_mcp.c
    clang -std=c99 -O2 "-Wl,/STACK:16777216" build/wired_mcp.c build/libwired.a -o build/wired_mcp.exe
    ./build/lainc_stage2.exe tools/wired/entries/sexpr.lain --pkg wired=tools/wired/lib --use-lib build/libwired.lmeta --opt --out build/wired_sexpr.c
    clang -std=c99 -O2 "-Wl,/STACK:16777216" build/wired_sexpr.c build/libwired.a -o build/wired_sexpr.exe

## Test

    ./build/wired_cli.exe --self-test
    ./build/wired_cli.exe --emit-demo build/wired_demo.c
    ./build/wired_cli.exe --reduce-demo
    ./build/wired_mcp.exe --self-test
    ./build/wired_sexpr.exe --self-test
    ./build/wired_sexpr.exe --rpc-test
    ./build/wired_sexpr.exe --sexpr-test
    ./build/wired_sexpr.exe --v4-test
    ./build/wired_sexpr.exe --v5-test
    ./build/wired_sexpr.exe --v6-test
    ./build/wired_sexpr.exe --v65-test
    ./build/wired_sexpr.exe --v68-test
    ./build/wired_sexpr.exe --v69-test
    ./build/wired_sexpr.exe --v70-test

Wired seeds no package format beyond lib/pkg.lain and no JavaScript tooling.
See AGENT_SPEC.md for the command schema, package archive details in
PKG_ARCHIVE.md, and per-directory README files for selfhost, graphcore, and viz.
