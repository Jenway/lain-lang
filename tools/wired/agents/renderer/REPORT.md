# Fixed-point ray marching renderer topology report

## Published packages

Published in build/wired_pkgs through the wired_seed stdio RPC package operations:

| Package | Type | hash | required_effects |
| --- | --- | --- | --- |
| std/fixed/mul | topology | 3f76579e8260bf63 | 0 |
| std/fixed/div | topology | 247826f866ba77b6 | 0 |
| std/fixed/isqrt | topology | c9d0c1acb8e457a8 | 0 |
| std/fixed/abs | topology | 3a037ba4526b718e | 0 |
| std/vec3/make | macro | df30f1f6c7860699 | - |
| std/vec3/x | macro | c2d5dcf778015a34 | - |
| std/vec3/y | macro | f4ed544591dea6d2 | - |
| std/vec3/z | macro | 3f2f80b48f48c620 | - |
| std/vec3 | macro bundle (4 macros) | b87eabb680a08172 | - |
| std/vec3/add | topology | 6255a351cfed734a | 0 |
| std/vec3/sub | topology | aaf1dddec5896ebe | 0 |
| std/vec3/dot | topology | 6751725aa251c678 | 0 |
| std/vec3/norm | topology | 3ddf14af7bcd1f80 | 0 |
| render/sdf_scene | topology | b519c4c1a8f941d5 | 0 |
| render/ray_march | topology | 89873bb3d6a1938c | 0 |
| render/render_pixel | topology | e26172379c9c3d44 | 0 |

Disk files are under build/wired_pkgs/: std_fixed_{mul,div,isqrt,abs}.pkg,
std_vec3{,_add,_sub,_dot,_norm,_make,_x,_y,_z}.pkg,
render_{sdf_scene,ray_march,render_pixel}.pkg.

## Retained image artifacts

- render_640x360.ppm: final 640x360 binary P6 PPM image (691215 bytes).
- render_640x360.png: PNG of the same pixels (17990 bytes; signature, IHDR, IDAT
  pixels byte-readback verified).
- preview_8x4.ppm: 8x4 PPM preview rendered directly by the Lain VM (107 bytes).

## Implementation

@std/fixed uses Q16.16 (ONE=65536). mul explicitly handles negative floor
rounding because engine shr is logical right shift; div uses signed division;
isqrt shifts left 16 then runs 22 Newton iterations; abs handles negative values.

@std/vec3 uses WireBundle (values / val-at) for 3D vectors without buffers or
struct memory. std/vec3/make, x, y, z are macros; add, sub, norm return 3 values
through (values ...) and callers destructure with let-values; dot calls
@std/fixed/mul; norm calls @std/vec3/dot, @std/fixed/isqrt, and @std/fixed/div.

render/sdf_scene computes the minimum distance to sphere (origin, radius 1) and
ground plane (y=-1): sphere distance uses @std/vec3/dot squared norm and
@std/fixed/isqrt; ray_march uses a Theta loop of at most 64 steps; render_pixel
normalizes the camera ray, calls ray_march, returns sky gradient on a miss,
computes normals by 6 sdf_scene center samples on a hit, normalizes through
@std/vec3/norm, computes diffuse lighting through @std/vec3/dot, and gives the
ground plane checkerboard coloring; render/main writes the P6 header and all
pixel bytes.

Call chain: render/main (nested Theta loops) -> render/render_pixel ->
render/ray_march (Theta loop) -> render/sdf_scene -> std/vec3/dot ->
std/fixed/mul, and render_pixel -> std/vec3/norm -> std/vec3/dot/isqrt/div.

## Recorded measurements

- Library test render/lib_test loaded packages in a fresh session and reduced:
  fuel_used=5906, outputs
  491520, -491520, -16384, 196608, 131072, 92681, 65536, 32768, 229376,
  2097152, 786432, 39373428000, 0.
  These correspond to mul(7.5,3)=7.5, mul(-7.5,3)=-7.5, mul(-0.5,0.5)=-0.25,
  div(7.5,2.5)=3, isqrt(4)=2, isqrt(2)=92681/65536, isqrt(1)=1, isqrt(0.25)=0.5,
  abs(-3.5)=3.5, dot((1,2,3),(4,5,6))=32, vec3 add/sub combination=12,
  norm(3,4,0) combined value 39373428000, norm(0,0,0)=(0,0,0).
  emulated C99 for the same region produced 13 matching stdout lines in clang -O2.
- High-resolution render: emitted C99 (27681 bytes) compiled with clang -O2;
  native run produced 691215 bytes in about 822 ms (second run 888 ms).
- Image verification: 640x360, P6 header 15 bytes, raster 691200 bytes,
  362 unique colors, entropy 5.4532 bits, non-background ratio 0.8269, all channel
  variances nonzero, degenerate=false. PNG readback verified signature, IHDR
  dimensions, and decompressed IDAT pixels byte-identical.
- SHA-256:
  5ff4af81f79ef8097f1a7447994c2a348115387f29e759b16333d1e8b5088161
  tools/wired/agents/renderer/render_640x360.ppm
  d5c27d0c9ee28c70a59d45f43fe2217ebbd106ec7016b669e3f304be4e8c62c4
  tools/wired/agents/renderer/render_640x360.png
  97bf6e5faa2ce3a22a9cb926eaf9e0007d733b3c00689079d3ab087cd8fdaf57
  tools/wired/agents/renderer/preview_8x4.ppm
- Lain-VM preview: render/preview 8x4 complete PPM reduce fuel_used=641481,
  stdout 107 bytes (15-byte header + 96-byte raster), preview_8x4.ppm validated.
  render/preview_sum 32x18 packed pixel sum reduce fuel_used=9522615, output
  2627508113; emitted C99 native run matched 2627508113 in 114.1 ms.
- Full-session node counts after loading all packages and rebuilding render/main:
  store total 1056 nodes, 142 regions. Recursive per-region totals:
  std/fixed/mul 6 top / 3 subregions / 12 recursive;
  std/fixed/isqrt 5 / 1 / 5; std/vec3/dot 5 / 1 / 5; std/vec3/norm 7 / 1 / 7;
  render/sdf_scene 11 / 3 / 26; render/ray_march 15 / 3 / 21;
  render/render_pixel 16 / 14 / 91; render/main 37 / 31 / 286.
- WireBundle worked for 3D vector values with zero heap allocation. Region
  parameter types expand to individual i64 values; callers destructure and
  recombine values; loop bodies require promoting external values to loop state.

The published packages in build/wired_pkgs and the PPM/PNG artifacts in this
directory are retained deliverables.
