# Wired Graph Core (self-hosted Wired subset)

This directory contains a genuine Wired-in-Wired subset of Wired's graph engine. The implementation source is the checked-in Wired S-expression source under tools/wired/graphcore/src/*.wired. The Lain-Lang loader evaluates those sources with tools/wired/frontend/sexpr/sexpr.lain and publishes them as real Wired topology packages through tools/wired/lib/pkg.lain. The Lain-Lang harness loads those packages from disk in a fresh session and executes them with the Wired lowerer and Lain VM engine.

This implementation uses only WiredGraph sources, Lain-Lang loader and harness files, and published packages; it has no JavaScript component, and no .sexpr files are written to disk. build/graphcore_test is build output only.

## Source and packages

- tools/wired/graphcore/src/store.wired -> region/package selfhost/graphcore/store
- tools/wired/graphcore/src/verify.wired -> region/package selfhost/graphcore/verify
- tools/wired/graphcore/src/topo.wired -> region/package selfhost/graphcore/topo
- tools/wired/graphcore/loader.lain reads the three .wired files, evaluates each with sex_eval_region, commits it, and publishes it with pkg_publish_topology into build/graphcore_test/pkgs.
- tools/wired/graphcore/harness.lain loads the three packages with pkg_macro::pkg_load_into into a fresh SexEnv/GraphStore, runs every fixture through lower_to_ir + Engine, captures print-i64 output via the putchar capability, compares to expected values, and checks host store/verify reference behavior.

## ABI note

reduce_region initializes entry parameter slots to zero and exposes no parameter-passing API. The harness uses the supported public kernel path instead: lower_to_ir produces the Wired IR, the root frame is pushed with Tcb::push_frame, and the i64 entry parameter slots are initialized through Tcb::slots before Engine::run_slice. The linear io parameter is skipped for root regions by the lowerer, so the argument vector corresponds exactly to the i64 entry parameters. The regions return outputs through print-i64 and consume/free their linear:buf arena before returning.

## Error codes

Host verify ErrCode values are reused where applicable:

- 0 ERR_OK
- 1 ERR_BAD_PORT
- 2 ERR_BAD_REGION
- 3 ERR_REGION_MISMATCH
- 4 ERR_POLARITY
- 5 ERR_PORT_OCCUPIED
- 6 ERR_TYPE_MISMATCH
- 7 ERR_LINEAR_VIOLATION
- 8 ERR_CYCLE
- 9 ERR_DANGLING_PORT
- 12 ERR_CAPACITY (graphcore extension for fixed-capacity arena exhaustion)

Verify validation order is: capacity check (12), bad expected region id (2), port range (1), region mismatch (3), node existence (9), polarity (4), occupancy (5), type compatibility (6), linear destination Dup/Drop (7), then bounded Kahn cycle check over accepted node edges (8). Accepted wires count is reported separately; cycle rejection happens during the commit-validation phase after wires are accepted, so the accepted count can be nonzero with final code 8.

## Functionality and honest scope

### store (selfhost/graphcore/store)

Parameters (after the linear io token): cap, n_nodes, mode, n_edges, e0..e7, lookup_id.
Outputs printed as integers: code, live_nodes, live_edges, lookup, edge_checksum.

- Fixed capacity cap supplied at runtime; capacity exhaustion returns 12 explicitly with no truncation. cap must be 1..100000.
- Buffer-backed integer tables for nodes, packed edges (src<<32 | dst), indegree, queue, and metadata inside linear:buf.
- Node table entries are 1000 + node id; lookup returns the value for a live node id or -1.
- mode 0: transaction starts at edge 0 with old lengths 0; mode 1: the first n_edges-1 edges form the committed baseline and the last edge is added inside the transaction.
- Transaction records old node/edge lengths and tx journal count. Validation rejects bad endpoints (9), duplicate/unicast occupancy per node source/destination (5), and cycles via Kahn commit validation (8). On rejection rollback restores the old node/edge lengths and preserves the baseline edge data; on success commit leaves the new lengths. Output code still reports the rejection error after rollback.
- Edge checksum is sum over live edges of src*1000 + dst + 1.
- Supports up to 8 edge descriptors per invocation and one out/in occupancy per node, matching Wired's unicast port model. The arena is per invocation because a root reduce/engine call cannot accept a linear:buf parameter; persistent cross-call arena state is outside this subset.

### verify (selfhost/graphcore/verify)

Parameters: n_ports, n_wires, region_id, n_nodes, p0..p7, w0..w7 (after linear io).
Outputs: code, accepted_wire_count.

Fixed runtime capacities: n_ports, n_wires, n_nodes <= 8; larger requests return 12.
Port descriptor bitfields: region = bits 32..47, node = bits 16..31, type = bits 8..15 (1=i64, 2=bool, 3=linear), polarity = bits 4..7 (0=In, 1=Out), kind = bits 0..3 (0=normal, 1=dup, 2=drop).
Wire descriptor: src_port = bits 32..63, dst_port = bits 0..31.

Checks port existence/range, region match against region_id (and negative region_id -> ERR_BAD_REGION), referenced node existence, Out->In unidirectional polarity, one wire per src/dst port occupancy, equal types, linear-to-Dup/Drop rejection, and cycle detection over the accepted node graph using buffer-backed indegree/queue Kahn processing. Effect firewall and cross-region committed-target checks from the host verifier are not represented in this fixture descriptor subset.

### topo (selfhost/graphcore/topo)

Parameters: n_nodes, n_edges, e0..e7 (after linear io).
Outputs: code, processed_count, encoded_order.

Fixed runtime capacities: n_nodes <= 8, n_edges <= 8; larger requests return 12. Invalid edge endpoints return 9. Edges are packed as src<<32 | dst.
Kahn topological ordering uses buffer-backed indegree and ready-queue tables. At each step the queue is scanned to select the smallest ready node id, giving deterministic ascending-id tie order. The queue is buffer-backed and updated as outgoing edges are relaxed. A cycle is reported with explicit code 8 when processed_count < n_nodes. The output order is encoded as acc = acc*16 + node in 4-bit digits (up to 8 nodes stays positive in i64).

## Build and test

Run from the repository root (Windows Git Bash, forward slashes):

    mkdir -p build/graphcore_test
    ./build/lainc_stage2.exe tools/wired/graphcore/loader.lain --pkg wired=tools/wired/lib --use-lib build/libwired.lmeta --opt --out build/graphcore_test/loader.c
    clang -std=c99 -O2 "-Wl,/STACK:16777216" build/graphcore_test/loader.c build/libwired.a -o build/graphcore_test/loader.exe
    ./build/graphcore_test/loader.exe
    ./build/lainc_stage2.exe tools/wired/graphcore/harness.lain --pkg wired=tools/wired/lib --use-lib build/libwired.lmeta --opt --out build/graphcore_test/harness.c
    clang -std=c99 -O2 "-Wl,/STACK:16777216" build/graphcore_test/harness.c build/libwired.a -o build/graphcore_test/harness.exe
    ./build/graphcore_test/harness.exe

The loader creates build/graphcore_test/pkgs and writes selfhost_graphcore_store.pkg, selfhost_graphcore_verify.pkg, selfhost_graphcore_topo.pkg. For a clean publish remove build/graphcore_test/pkgs first. The harness returns exit code 0 and prints ALL PASS when every fixture and host reference check passes.

## Fixtures covered

- store: committed insertion chain (0,4,3,1002,3009), rollback restoring baseline on cycle (8,3,2,1002,1005), rollback restoring baseline on occupied wire (5,3,2,1002,1005), edge capacity exhaustion (12,0,0,-1,0), node capacity exhaustion (12,0,0,-1,0), invalid lookup (-1), mode1 committed final edge, dangling endpoint rollback (9,3,0,1002,0).
- verify: valid two wires (0,2), cycle (8,3), polarity (4,0), type mismatch (6,0), occupied port (5,1), linear-to-dup (7,0), dangling node (9,0), bad port (1,0), region mismatch (3,0), capacity (12,0), negative region id (2,0).
- topo: lexicographic tie fixture order [1,2,0,3] encoded 4611, 6-node DAG [0..5] encoded 74565, cycle (8,0,0), capacity (12,0,0), dangling endpoint (9,0,0).
- host comparisons: host wire_checked cycle/linear/occupied/bad-port/polarity/type mismatch expectations.
