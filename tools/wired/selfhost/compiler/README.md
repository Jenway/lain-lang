# Self-hosted WiredGraph compiler (Lain subset to LAINIR02)

This directory contains a compiler written as durable WiredGraph packages
(.wired files) plus a Lain-Lang harness (harness.lain). The compiler parses a
small Lain-Lang subset, lowers it to a single-procedure module, and emits real
LAINIR02 bytes that the self-hosted LAINIR decoder/verifier/interpreter in
tools/wired/selfhost/lainir/ and the bootstrap build/lainvm.exe can execute.
No JavaScript driver or generator is involved.

## Packages and phases

harness.lain reads every .wired file in this directory and publishes it in
dependency order as selfhost/wiredc/<file-stem> through pkg_init/pkg_publish into
build/compiler_test/pkgs. The main package is selfhost/wiredc/compile with
interface:

    selfhost/wiredc/compile (w linear:buf) (src_len i64)
      -> (w_out linear:buf) (ok i64) (err i64) (nbytes i64)

Source bytes are read from workspace cells starting at 8192. Packages cover the
lexer (tokput/tokget/lstep/lex/opscan and friends), token/operator tables
(keyword/operator classification and precedence), parser and expression
reduction (sstep/pstep/estep/efinish/reduce_top/cp_step and friends), IR output
(emit/irput/cg_head/cg_inst/outbyte/outvar/getchunk), and top-level compile.
On success ok=1, err=0, nbytes is the encoded LAINIR02 byte count. On failure
ok=0, nbytes=0, and no output artifact is produced by the harness.

## Supported Lain subset

- One procedure in the recognized form:
  let main = func() -> i64 { ... };
  A second function header is rejected.
- Declarations and assignments:
  let name: i64 = expr;
  let name = expr;
  name = expr;
- Statements: if cond { ... } else { ... } (else arm optional),
  while cond { ... }, return expr; and nested bodies inside control flow.
- Expressions: decimal integer literals, variable references, unary minus,
  parentheses, binary arithmetic + - * / %, and comparisons == != < > <= >=.
  Precedence is comparisons < additive < multiplicative < unary minus.
- Types: i64 only.

Outside this subset, the compiler rejects the program or is not expected to
support it: additional functions, function calls, recursion, globals, other
types (bool, structs, enums, strings, arrays), buffers, and print/effect
operations.

Generated modules use the LAINIR02 marker with one main procedure and integer
local slots; instructions are emitted from the declared instruction subset
(Const, arithmetic, comparisons, Alloca/Load/Store, If/Else/EndIf, Loop/EndLoop,
Return). The self-hosted LAINIR verifier and interpreter support a larger subset
documented in tools/wired/selfhost/lainir/README.md.

## Output limits and workspace

- Compiler workspace buffer: WORK_CAP = 16384 cells; source bytes start at cell
  8192; IR records are built in workspace and encoded into LAINIR02 output.
- Parser may emit at most 512 IR instruction records before codegen reports
  error 6.
- Encoded LAINIR02 output must fit in 256 bytes; larger output reports error 6.
- Symbol and instruction table capacities are fixed by the workspace layout;
  exhaustion reports error 6.

## Error codes

Compiler result err values:

- 0: success
- 1: lex error (unknown character or operator)
- 2: integer literal overflow
- 3: syntax/parse error (malformed declaration, statement, or expression)
- 4: unknown symbol (reading or assigning an undeclared variable)
- 5: duplicate variable declaration
- 6: capacity or output-size limit exceeded

On any nonzero compiler error the harness removes the requested output path and
treats compilation as failed. Harness-only setup failures print distinct
messages and return harness error codes 99 (source read failure), 98 (eval
failure), or 97 (reduce response parse failure).

## Build and test

Run from the repository root in Git Bash:

    mkdir -p build/compiler_test
    ./build/lainc_stage2.exe tools/wired/selfhost/compiler/harness.lain --pkg wired=tools/wired/lib --use-lib build/libwired.lmeta --opt --out build/compiler_test/harness.c
    clang -std=c99 -O2 "-Wl,/STACK:16777216" build/compiler_test/harness.c build/libwired.a -o build/compiler_test/harness.exe
    ./build/compiler_test/harness.exe --publish
    ./build/compiler_test/harness.exe --test

Modes:

- --publish publishes selfhost/wiredc/* packages into build/compiler_test/pkgs and
  prints RESULT PASS publish.
- --test publishes compiler and LAINIR packages into build/compiler_test/pkgs,
  compiles fixture tests, runs out.lir and out_ifelse.lir through the self-hosted
  LAINIR interpreter and build/lainvm.exe, checks negative fixtures produce no
  output file, and prints RESULT PASS all on success.
- --compile <src> <out> compiles one source file to the given output path. It
  prints COMPILE <src> ok=... err=... nbytes=... and exits 0 on success, 1 on
  failure (2 for missing arguments).

Fixture expectations:

- tests/sum.lain: let sum 1..10 -> out.lir result 55; interpreter status 0 and
  build/lainvm.exe exit code 55.
- tests/ifelse.lain: arithmetic with if/else and while -> out_ifelse.lir result
  21; build/lainvm.exe exit code 21.
- tests/neg_syntax.lain: err 3.
- tests/neg_overflow.lain: err 2.
- tests/neg_unknown.lain: err 4.

All negative runs leave no output file at the compile output path.

## Honest limits

This is a small compiler for one Lain subset, not a general Lain-Lang compiler.
It supports one main procedure with i64 locals, arithmetic/comparisons, if/else,
while, and return. It does not support function calls, recursion, user-defined
types, structures, enums, strings, buffers, effects, or printing; source and
module sizes are bounded by the fixed workspace and 256-byte LAINIR02 output
limit. Generated programs depend on the self-hosted LAINIR decoder/verifier/
interpreter limits documented in tools/wired/selfhost/lainir/README.md.
