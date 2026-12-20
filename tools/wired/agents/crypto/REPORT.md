# SipHash-2-4 Wired topology report

## Published packages

- crypto/siphash_round
  - optimized hash: f82cfd7eac5a47ec
  - fuel_hint: 38
  - node count: 46 (independent engine session inspect)
  - baseline hash: 19fbe1ffa9a82c05
- crypto/siphash24
  - optimized hash: a5a8973931030d14
  - fuel_hint: 1340
  - node count: 370 (independent engine session inspect)
  - baseline hash: 4e485b6e99c53c5f

Package files:

- build/wired_pkgs/crypto_siphash_round.pkg
- build/wired_pkgs/crypto_siphash24.pkg

## Interfaces

- crypto/siphash_round: inputs (v0 i64) (v1 i64) (v2 i64) (v3 i64), outputs
  (o0 i64) (o1 i64) (o2 i64) (o3 i64), one standard SIPROUND.
- crypto/siphash24: inputs (k0 i64) (k1 i64) (m0 i64) ... (m7 i64) (len i64),
  output (h i64). Message bytes are packed little-endian into 8 64-bit words with
  unused high bytes zeroed; len is 0..64.

## Baseline to optimized measurements

- SipRound (single-output measurement region, direct region reduce)
  - baseline: fuel_used 41, node_count 48, 12 constant nodes (shift constants
    repeated inline in each rotation expression)
  - optimized: fuel_used 38, node_count 46, 9 constant nodes (9 unique shift
    constants shared through let; 26 prim + 9 const + 3 fixed overhead = 38)
- Full SipHash-2-4
  - baseline: length 63 benchmark region fuel_used 1753, length 64 benchmark
    region fuel_used 1961, direct len=0 call fuel_used 388, node_count 621
  - optimized: length 63 benchmark region fuel_used 1340, length 64 benchmark
    region fuel_used 1484, direct len=0 call fuel_used 318, node_count 370
  - reduction at length 63: 413 fuel (about 23.6%) and 251 nodes (about 40.4%)
  - optimization methods: shared shift constants in loops; word-state shifting
    instead of nested per-round if selection; expanded 2-round block and 4-round
    finalize topology; shared finalize constants through let.

## Fuel gate publication record

- crypto/siphash_round
  - baseline publish: hash 19fbe1ffa9a82c05, required_effects 0, skipped_slower false
  - candidate_fuel=41 republish: skipped_slower true, package SHA-256 unchanged
    (0729d63c6e678132e10ec81a06962c35d0db7d4e6831df58d8283d59ac4ba40f)
  - candidate_fuel=38 optimized publish: hash f82cfd7eac5a47ec, skipped_slower false
- crypto/siphash24
  - baseline publish: hash 4e485b6e99c53c5f, required_effects 0, skipped_slower false
  - candidate_fuel=1753 republish: skipped_slower true, package SHA-256 unchanged
    (8c810b72db42d3cf3b52be3c144d2067d2662667a3487921025397467541a578)
  - candidate_fuel=1340 optimized publish: hash a5a8973931030d14, skipped_slower
    false, final package SHA-256
    d4c7b797a876412f68f9d4030c87ed3c7fd6d87e13c6c98b82a1f86cc790277b
- Final pkg_list cards:
  crypto/siphash24 inputs 11 x i64, outputs 1 x i64, required_effects 0,
  fuel_hint 1340, kind topology;
  crypto/siphash_round inputs 4 x i64, outputs 4 x i64, required_effects 0,
  fuel_hint 38, kind topology.

## Official vectors and consistency checks

Key = 000102030405060708090a0b0c0d0e0f, message bytes = 0..len-1. Recorded
16-hex-digit results:

    L=0  726fdb47dd0e0e31
    L=1  74f839c593dc67fd
    L=2  0d6c8009d9a94f5a
    L=7  ab0200f58b01d137
    L=8  93f5f5799a932462
    L=15 a129ca6149be45e5
    L=16 3f2acc7f57c29bdb
    L=31 32d892fad841c342
    L=32 7127512f72f27cce
    L=63 958a324ceb064572
    L=64 acd2c40b8502cad8

Verification performed during package development:

- BigInt reference implementation self-test passed on 6 official vectors.
- crypto/siphash_round checked on 4 input states through a driver region calling
  @crypto/siphash_round with print-i64 output; reduce results matched the reference.
- crypto/siphash24 checked on all 65 lengths L=0..64 in batches of 4 vectors;
  reduce results matched the reference.
- C99 checks: emitted C99 for 10 lengths (0,1,7,8,15,16,31,32,63,64) and for 4
  SipRound states was compiled with clang -std=c99 -O1 and executed; native stdout
  matched the reference and the 4-vector chunked reduce output.
- Recorded harness summary: RESULT PASS (reference 6 vectors, SipRound 4/4,
  SipHash24 65/65 across 17 batches, C99 SipHash24 10/10, C99 SipRound 4/4).

The published .pkg files in build/wired_pkgs are the retained deliverables and
load normally through the current wired_seed pkg_load / auto-load path.
