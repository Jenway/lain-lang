# Wired Graph Atlas

Static, offline HTML/CSS/SVG atlas for Wired internal graphs. The generator is written in Lain-Lang (`viz_gen.lain`) and reads real graph JSON exported from `build/wired_sexpr.exe --stdio` (`eval_sexpr` + `inspect`). The output contains only HTML, CSS and inline SVG: no `<script>` tags, no JavaScript files and no external network assets.

## Files

- `viz_gen.lain` — Lain-Lang atlas generator. Parses JSON with `std::json`, computes deterministic SVG layouts and writes the static site.
- `demo_graph.json` — real exported demo graph (`fib`, `stats_sum`, `stats_demo`), 11 regions, 63 nodes, 84 wires, 168 ports.
- `build/wired_viz/` (generated) — `index.html`, `region-<id>.html` for every region, and `styles.css`.

## Build and run

Run from the repository root:

```powershell
.\build\lainc_stage2.exe tools/wired/viz/viz_gen.lain --opt --out build/wired_viz_gen.c
clang -std=c99 -O2 "-Wl,/STACK:16777216" build/wired_viz_gen.c -o build/wired_viz_gen.exe
.\build\wired_viz_gen.exe --in tools/wired/viz/demo_graph.json --out build/wired_viz
```

Default arguments are `--in tools/wired/viz/demo_graph.json` and `--out build/wired_viz`, so the last command can be shortened to `.\build\wired_viz_gen.exe`. Use `--help` for usage. Open `build/wired_viz/index.html` directly from disk (`file://` works) in any browser.

The output directory is created when missing and existing files are overwritten on regeneration.

## Input schema

The generator expects the JSON shape produced by the existing Wired graph export:

- top level: `meta`, `stats`, `regions`, `nodes`, `wires`;
- `meta`: `name`, `engine`, `generatedAt`, `elapsedMs`, `source`;
- `regions[]`: `id`, `name`, `kind`, `parentId` (null for roots), `inputs[]`, `outputs[]`, `requiredEffects`, `effects[]`, `nodes[]`, `stats`;
- `nodes[]`: `id`, `kind`, `label`, `in[]`, `out[]`, `regionId`, `regionKind`, `callTarget` (`null` or `{regionId, name}`), `signature`; kind-specific fields `val`, `op`, `body_region`, `then_region`, `else_region`;
- port entries: `id`, `ty`, `wired`, `wire_id`, `label`;
- `wires[]`: `id`, `regionId`, `srcPort`, `dstPort`, `srcNode`, `dstNode`, `srcLabel`, `dstLabel`, `ty` (plus source/destination kind and direction metadata).

The reader uses `std::json` from the standard library; all numeric values must be JSON integers (the exported graph satisfies this) and strings must not rely on `\uXXXX` escapes (the `std::json` parser decodes the standard short escapes).

## Generated atlas features

- Overview page with summary counts, region hierarchy tree, node-kind table, source program, and an SVG region map with clusters, parent-child connectors and dashed `call_region` call edges.
- One page per region with a deterministic layered SVG topology:
  - level assignment by bounded wire relaxation, fixed column width and cumulative column stacking with per-node heights derived from port count, so nodes do not overlap;
  - nodes show id, kind, label/op/value/call target/subregion fields, and every input/output port with label and type;
  - wires are cubic curves from output port to input port with arrowheads and type-based color classes;
  - region cluster background and region title/counts.
- Real node/port/wire labels, types, signatures, region inputs/outputs, effects and required-effect bitmap are rendered and HTML-escaped.
- CSS-only interactions: hover/focus tooltips on nodes and wires, wire highlight on hover/focus, native `<details>` sections for node/port/wire details, and anchor navigation between SVG nodes and detail entries.
- Every generated file contains no script elements, no JavaScript file references, and no `javascript:` URLs.

## Limits

- The deliverable is static: there is no client-side pan/zoom, drag repositioning, search/filter, keyboard camera control, minimap, animated flow/pulse, SSE stream, or live source evaluation/editing. Those features require JavaScript and are intentionally omitted.
- The layout is deterministic and avoids overlapping nodes, but it is not an interactive layout solver: very large graphs produce wide/tall SVG canvases and long edges may route through gaps or across other elements. Cycles are handled by bounded relaxation rather than a dedicated cycle layout.
- Tooltips are rendered inside the SVG; content outside the viewBox is clipped by the browser.
- Regenerating into an existing directory overwrites `index.html`, `styles.css` and pages for the current regions, but does not delete stale `region-*.html` files left from a different graph; use a fresh output directory when switching graphs.
- Generation is a snapshot of the input JSON; refresh it by re-running the exporter and generator.
