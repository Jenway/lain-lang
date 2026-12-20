# Self-hosted LAINIR decoder, verifier, and interpreter in WiredGraph

This directory contains a real LAINIR bytecode toolchain written as durable
WiredGraph packages (`.wired` files), plus a Lain-Lang harness
(`harness.lain`). No JavaScript driver is involved.

## Packages

All packages are published with `pkg_init` / `pkg_publish` through the local
libwired command layer used by `harness.lain`.

Decoder pipeline:

- `rdvar`, `rdty`, `rdopt`, `rdstr`: LEB128 varints, type descriptors, optional
  operands, and strings copied into the module string/data blob.
- `inflate_copy`, `inflate_step`, `inflate`: LAINIR03 LZ tag/backreference
  decompressor into the raw workspace area.
- `copy_raw`: copies LAINIR02 raw bytes into the raw workspace area.
- `parse_param`, `parse_callarg`, `parse_inst_one`, `parse_data_one`, the
  `loop_*` helpers, `parse_proc_one`, `parse_raw`: parse the raw module into
  the module workspace area.
- `decode` (`selfhost/lainir/decode`): magic/header validation and full module
  decode.

Verifier:

- `verify_inst` (`selfhost/lainir/verify_inst`): per-instruction opcode, type,
  operand slot, control-flow target, call target/arity, SymAddr, Alloca, and
  Load/Store byte/alignment checks.
- `verify_proc` (`selfhost/lainir/verify_proc`): procedure record/table bounds,
  parameter/instruction/callarg validation, and If/Loop/Switch nesting depth
  balance.
- `verify` (`selfhost/lainir/verify`): module header marker/layout/size checks
  and verification of every procedure.

Runtime:

- Pure helpers: `maskv`, `ashift`, `sextv`, `arith2`, `cmp2`, `conv2`.
- Memory/slot helpers: `run_copy_seg`, `run_zero_slots`, `run_zero_mem`,
  `run_getslot`, `run_setslot`, `run_load_bytes`, `run_store_bytes`,
  `run_init`.
- Instruction handlers: `run_const`, `run_symaddr`, `run_arith`, `run_cmp`,
  `run_conv`, `run_alloca`, `run_lea`, `run_load`, `run_store`, `run_call`,
  `run_if`, `run_next`, `run_switch`, `run_case`, `run_break`, `run_yield`,
  `run_ret`, `run_falloff`, `run_assume`, `run_trapinst`, `run_badop`,
  `run_pop`, `run_pushcall`, `run_trap`, `run_condtrap`.
- `run_step` (`selfhost/lainir/run_step`): fetches the current instruction and
  dispatches all handlers.
- `run` (`selfhost/lainir/run`): initializes the runtime and executes up to
  `fuel` instructions.

## Interfaces

```
selfhost/lainir/decode (w linear:buf) (src_len i64)
  -> (w linear:buf) (ok i64) (err i64) (entry i64) (n_procs i64) (n_datas i64)

selfhost/lainir/verify (w linear:buf)
  -> (w linear:buf) (ok i64) (err i64) (detail i64) (n_procs i64)

selfhost/lainir/run (w linear:buf) (io linear:0) (fuel i64)
  -> (w linear:buf) (io linear:0) (result i64) (fuel_used i64)
     (status i64) (trap_code i64) (pc i64)
```

Input LIR bytes are copied into workspace cells starting at `SRC_BASE = 8192`.
`run` returns `status = 0` for a completed program, `status = 1` for a trap
(with `trap_code` and `pc` set), and `status = 2` when the fuel limit expires
while the program is still running.

## Workspace layout

The harness allocates `WORK_CAP = 12288` cells for the linear buffer:

- `0..4095`: decoded module area. Header at cells 0..15 (marker 1297040433,
  entry, ndatas, nprocs, data record base 16, procedure record base, used cells,
  string blob used, raw length). Data records are 6 cells each; procedure records
  are 14 cells each; parameter/instruction/callarg tables follow. Instruction
  records are 10 cells: op, ty tag, ty bits, dst, a, b, c, imm, aux, 0.
- `3072..3839`: string/data blob (768 bytes).
- `3840..4095`: decoder/verifier temporary scratch cells.
- `4096..8191`: decompressed/v2 raw bytes, then runtime byte memory
  (`MEM_BASE = 4096`, 4096 bytes).
- `8192..12287`: input source bytes at start, then runtime slots
  (`SLOT_BASE = 8192`, 2048 slots).
- `10240..11007`: runtime call frames, 24 cells per frame indexed by depth
  (`FRAME_BASE = 10240`, depth starts at 1, maximum depth 31).
- `11008..11135`: data segment base/length table (64 entries, 2 cells each).
- `11264..11275`: runtime control cells: internal status, result, trap code,
  pc, proc, depth, slot top, memory top, base, fuel used, trap pc, init error.
- `11300..11345`: cached current instruction fields, load/store temporary, and
  control-flow scanner scratch.

## Supported LAINIR subset

Decode:

- `LAINIR03` (LZ-compressed raw stream) and `LAINIR02` (raw varint stream).
- Module header, data segments, procedures, parameters, instructions, call args,
  and empty link_libs. `LAINIR01` is rejected as bad magic.
- LZ backreferences with length 3..18 and offset 1..4096; malformed/truncated
  streams return decode errors.

Verify and execute:

- `Const` (0), `SymAddr` (1), arithmetic `Add`..`Ashr` (10..22),
  comparisons `Eq`..`Sge` (30..39), conversions `Bitcast`/`Zext`/`Sext`/
  `Trunc`/`Ctz` (40..44), `Alloca`/`Lea`/`Load`/`Store` (50..53),
  `Call`/`CallIndirect` (60..61), `If`/`Else`/`EndIf` (70..72),
  `Loop`/`EndLoop` (73..74), `Switch`/`Case`/`Default`/`EndSwitch`
  (75..78), `Yield` (80), `Break` (81), `Continue` (82), `Return` (83),
  `Unreachable` (84), `Assume` (85), `Trap` (86).

Unsupported or rejected at runtime:

- `Param` (2): trap 10.
- Vector operations `Vec*` (90..95) and 16-byte `Load`/`Store`: trap 10.
- External procedure calls: trap 9.
- 64-bit unsigned `Udiv`/`Urem` when operands have the high bit set: trap 10.
- `LAINIR01` fixed-field format: decode error 1.
- Non-empty `link_libs`: decode error 8.

## Error and trap codes

Decode errors: 1 bad magic, 2 truncated header, 3 bad/oversized header, 4
truncated raw stream, 5 truncated compressed stream, 6 invalid backreference, 7
table overflow, 8 unsupported link_libs.

Verifier errors: 1 module header/marker/layout, 2 invalid opcode, 3
control-flow target/nesting, 4 invalid operand/operand kind, 5 call
target/arity, 6 type/alignment, 7 procedure/table bounds.

Runtime traps: 1 divide by zero, 2 signed division overflow, 3 shift range, 4
reserved, 5 slot out of range, 6 memory out of range, 7 bad call target, 8
frame/stack overflow, 9 unsupported external call, 10 bad operand or
unsupported opcode, 11 unreachable/Trap, 12 Assume failed, 13 bad module or
call argument table.

## Limits

- Source LIR length <= 4096 bytes; v3 raw length <= 4096 bytes.
- Module tables must fit below cell 3072; string/data blob <= 768 bytes.
- At most 64 data segments, 128 procedures, 64 parameters, 256 instructions per
  procedure, 512 call arguments per procedure, and 1024 value slots per
  procedure.
- Runtime memory 4096 bytes, slots 2048, call depth 31 (plus entry frame).

## Build and publish

```bash
cd /d/codeFiles/lain-lang
./build/lainc_stage2.exe tools/wired/selfhost/lainir/harness.lain --pkg wired=tools/wired/lib --use-lib build/libwired.lmeta --opt --out build/lainir_harness.c
clang -std=c99 -O2 "-Wl,/STACK:16777216" build/lainir_harness.c build/libwired.a -o build/lainir_harness.exe
./build/lainir_harness.exe --publish
```

`--publish` publishes all 64 packages in dependency order through `pkg_init`
and `pkg_publish`; every package source is the corresponding `.wired` file in
this directory.

## Acceptance tests

Compile the durable sample programs:

```bash
./build/lainc_stage2.exe tools/wired/selfhost/lainir/tests/sum.lain --emit-lir build/sum.lir
./build/lainc_stage2.exe tools/wired/selfhost/lainir/tests/fact.lain --emit-lir build/fact.lir
./build/lainir_harness.exe --run build/sum.lir 500
./build/lainir_harness.exe --run build/fact.lir 500
```

`sum.lir` computes `1 + ... + 10` and returns 55; `fact.lir` computes
`fact(6)` and returns 720. The harness output `outputs` array is:
`[d_ok, d_err, d_entry, d_procs, d_datas, v_ok, v_err, v_det, v_np, r_result,
r_used, r_status, r_trap, r_pc]`. Observed results:

```
sum:  outputs [1,0,0,1,0, 1,0,0,1, 55,156,0,0,26]
fact: outputs [1,0,1,2,0, 1,0,0,2, 720,53,0,0,3]
```

Cross-check with the bootstrap reference VM. Its exit status is the i64 result:
POSIX-style shells expose the value modulo 256, while Windows process exit
status may retain the full value:

```bash
./build/lainvm.exe build/sum.lir; echo sum_rc=$?
./build/lainvm.exe build/fact.lir; echo fact_rc=$?
```

Observed `sum_rc=55`; fact is 720 (modulo-256 shell status 208, Windows process
exit code 720).

Negative fixtures are produced by `tests/make_neg.ps1` from `build/sum.lir`
and minimal LAINIR02 modules:

```bash
powershell -NoProfile -ExecutionPolicy Bypass -File tools/wired/selfhost/lainir/tests/make_neg.ps1 -BasePath build/sum.lir -OutDir build/neg
for f in build/neg/*.lir; do
  echo ==== "$f"
  ./build/lainir_harness.exe --run "$f" 200
done
```

Observed `outputs` (decode, verify, run):

- `bad_magic.lir`: `[0,1,0,0,0, 0,1,0,0, 0,0,2,0,0]` decode bad magic error 1.
- `truncated.lir`: `[0,2,0,0,0, 0,1,0,0, 0,0,1,13,0]` decode truncated header error 2.
- `truncated_compressed.lir`: `[0,5,0,0,0, 0,1,0,0, 0,0,2,0,0]` decode compressed truncation error 5.
- `invalid_opcode.lir`: `[1,0,0,1,0, 0,2,0,1, 0,0,2,0,0]` verify invalid opcode error 2.
- `bad_jump.lir`: `[1,0,0,1,0, 0,3,0,1, 0,0,2,0,0]` verify jump target error 3.
- `bad_slot.lir`: `[1,0,0,1,0, 0,4,0,1, 0,0,2,0,0]` verify operand slot error 4.
- `div0.lir`: `[1,0,0,1,0, 1,0,0,1, 0,3,1,1,2]` runtime divide-by-zero trap 1.
- `mem_oob.lir`: `[1,0,0,1,0, 1,0,0,1, 0,2,1,6,2]` runtime memory out-of-range trap 6.
- `stack_overflow.lir`: `[1,0,0,1,0, 1,0,0,1, 0,31,1,8,0]` runtime frame overflow trap 8.
