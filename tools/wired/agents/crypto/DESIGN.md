# SipHash-2-4 Wired topology packages

## Scope

- Package namespace: crypto/.
- Published packages: crypto/siphash_round and crypto/siphash24 in build/wired_pkgs.
- No JavaScript driver or source generator is involved; the published packages are
  durable .pkg deliverables that can be loaded in a fresh wired_seed session with
  pkg_load or @crypto/siphash_round / @crypto/siphash24 auto-load.

## Package interfaces

- crypto/siphash_round: inputs (v0 i64) (v1 i64) (v2 i64) (v3 i64), outputs
  (o0 i64) (o1 i64) (o2 i64) (o3 i64). Performs one standard SIPROUND.
- crypto/siphash24: inputs (k0 i64) (k1 i64) (m0 i64) ... (m7 i64) (len i64),
  output (h i64). Message bytes are packed little-endian into m0..m7 with unused
  tail bytes zeroed; len is the byte count in 0..64. Output is a signed i64 whose
  bit pattern is the standard 64-bit SipHash result.

## Algorithm notes

- Rotation uses rotl(x, s) = (bit-or (shl x s) (shr x (- 64 s))); shr is logical
  right shift in both the Lain VM and the C99 backend.
- One SipRound uses 26 prim nodes (4 additions, 4 XORs, 6 rotations, 4 additions
  inside the rotation formulation) and needs 9 distinct shift constants: 13, 51,
  16, 48, 32, 21, 43, 17, 47. The shared-constant version has the theoretical
  opcode fuel lower bound 26 + 9 + 3 = 38; the inline-constant version uses 41.
- Full SipHash-2-4 keeps v0..v3 and block state in a multi-state loop and expands
  the fixed 2-round block processing, 2-round final block, and 4-round finalize
  into straight-line topology.
- The optimized form shares shift constants and intermediates with let/step-let,
  removes nested per-round if selection in favor of word-state shifting, and
  expands fixed rounds to lower instruction count.

## Acceptance criteria

- Official vectors: key = 000102030405060708090a0b0c0d0e0f, message bytes 0..len-1
  for lengths 0..63, all 16 hex digits match.
- Publishing uses only_if_faster=true with measured candidate_fuel; slower
  candidates return skipped_slower=true and leave the existing package intact.
- Baseline and optimized forms record fuel_used and node_count.
- Key vectors are checked through Lain-VM reduce and through emit_c99 followed by
  clang compilation and native execution.
