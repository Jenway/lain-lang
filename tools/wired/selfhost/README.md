# WiredLang self-host components

This directory contains WiredGraph self-host packages and Lain-Lang harnesses. All
sources are WiredGraph (.wired) or Lain-Lang (.lain) files; no JavaScript driver is
used to build, publish, or test these components.

## Subdirectories

- tools/wired/selfhost/lainir/ — real LAINIR decoder, verifier, and interpreter
  written as WiredGraph packages under selfhost/lainir/*, with harness.lain,
  tests/sum.lain, tests/fact.lain, and tests/make_neg.ps1. See lainir/README.md for
  package interfaces, supported LAINIR subset, error/trap codes, workspace layout,
  limits, and negative fixture instructions.
- tools/wired/selfhost/compiler/ — WiredGraph compiler packages under
  selfhost/wiredc/* that compile a small single-procedure Lain subset to real
  LAINIR02, with harness.lain and tests/{sum,ifelse,neg_syntax,neg_overflow,neg_unknown}.lain.
  See compiler/README.md for syntax, error codes, commands, and limits.

Related sibling components:

- tools/wired/graphcore/ — WiredGraph graph core packages (selfhost/graphcore/store,
  verify, topo) with loader.lain, harness.lain, and README.md.
- tools/wired/viz/ — Lain-Lang static graph atlas generator viz_gen.lain with
  README.md and demo_graph.json.

## Build and test commands

LAINIR decoder, verifier, and interpreter:

    ./build/lainc_stage2.exe tools/wired/selfhost/lainir/harness.lain --pkg wired=tools/wired/lib --use-lib build/libwired.lmeta --opt --out build/lainir_harness.c
    clang -std=c99 -O2 "-Wl,/STACK:16777216" build/lainir_harness.c build/libwired.a -o build/lainir_harness.exe
    ./build/lainir_harness.exe --publish

Then compile and run tests as described in lainir/README.md:

    ./build/lainc_stage2.exe tools/wired/selfhost/lainir/tests/sum.lain --emit-lir build/lainir_sum.lir
    ./build/lainc_stage2.exe tools/wired/selfhost/lainir/tests/fact.lain --emit-lir build/lainir_fact.lir
    ./build/lainir_harness.exe --run build/lainir_sum.lir 500
    ./build/lainir_harness.exe --run build/lainir_fact.lir 500

WiredGraph compiler subset:

    mkdir -p build/compiler_test
    ./build/lainc_stage2.exe tools/wired/selfhost/compiler/harness.lain --pkg wired=tools/wired/lib --use-lib build/libwired.lmeta --opt --out build/compiler_test/harness.c
    clang -std=c99 -O2 "-Wl,/STACK:16777216" build/compiler_test/harness.c build/libwired.a -o build/compiler_test/harness.exe
    ./build/compiler_test/harness.exe --publish
    ./build/compiler_test/harness.exe --test

The compiler harness --test mode publishes compiler and lainir packages into
build/compiler_test/pkgs, compiles the fixture programs, runs them through the
self-hosted LAINIR interpreter, and cross-checks results with build/lainvm.exe;
success prints RESULT PASS all.
