# WiredLang package archive (wired.pack)

## Storage layout

Package directories keep legacy single-package files named sanitized-name.pkg.
When a directory contains `wired.pack`, new publishes update the archive atomically and
listing/loading merges archive entries with any remaining legacy `.pkg` files.

`wired.pack` is a single binary file with header, records, footer index and trailer:

- Header (16 bytes): `u64 PACK_MAGIC`, `u64 PACK_VERSION`.
- Records: `[u64 name_len][name bytes][u64 payload_len][payload bytes]`.
  Each payload is the complete legacy package file encoding (header + package payload).
- Index: `u64 count`, then per entry `[u64 name_len][name bytes][u64 offset][u64 length][u64 fnv64(payload)]`.
- Trailer (40 bytes): `u64 PACK_FOOTER_MAGIC`, `u64 PACK_VERSION`,
  `u64 index_offset`, `u64 index_length`, `u64 checksum` where `checksum` is
  FNV-1a 64 over all bytes before the trailer.

All multi-byte integers are little-endian. Reading an archive validates:

- minimum size, header/footer magic and version;
- trailer index bounds: `index_offset >= 16`, `index_offset + index_length == file_len - 40`;
- global FNV-1a checksum over the prefix before the trailer;
- index framing, entry count limit, non-empty names, entry offset/length within
  `[16, index_offset]`, and per-entry FNV-1a hash;
- exact index consumption (no trailing garbage).

Any failure returns `ERR_BAD_ARCHIVE` and rejects the operation.

## Atomic writes

Archive updates and legacy package writes use a temporary file in the package directory
(`.tmp_<name>_<pid>_<monotonic_ns>.pkg`), then an atomic replace
(MoveFileEx on Windows, rename on POSIX). Failed writes remove the temporary file.
Successful commits leave no temporary files.

## RPC operations

- `pkg_init {"dir":"build/wired_pkgs"}`: ensure directory exists and set session package dir.
- `pkg_publish`, `pkg_publish_macro`, `pkg_publish_macro_bundle`:
  - if `wired.pack` exists, update that package entry in the archive atomically;
  - otherwise write the legacy `.pkg` file atomically.
  - `only_if_faster` checks the current package fuel hint in the archive first, then legacy files.
- `pkg_list`: scans the archive index and legacy `*.pkg` files, de-duplicates by package name
  (archive entries take precedence), and preserves all existing JSON card fields
  (`name`, `hash`, `inputs`, `outputs`, `required_effects`, `fuel_hint`, `kind`, `macro_sigs`).
  A corrupt archive returns `{"ok":false,"err":"ERR_BAD_ARCHIVE"}`.
- `pkg_load {"name":"a/b"}`: looks up the archive first, then the legacy `.pkg` path.
  A corrupt archive returns `ERR_BAD_ARCHIVE`; missing packages still return `ERR_NOT_FOUND`.
- `pkg_pack {"dir":"build/wired_pkgs"}`: compacts all legacy `.pkg` files plus existing
  archive entries into one new archive, atomically commits `wired.pack`, and only after
  a successful commit removes the migrated legacy files. Returns
  `{"ok":true,"dir":...,"packed":N,"removed":M,"entries":T}`.

## Verification

`./build/wired_sexpr.exe --v70-test` covers legacy publishing/loading, archive migration
(`pkg_pack`), archive list/load, publish/update through the archive, macro and macro-bundle
updates, `only_if_faster`, temporary-file cleanup, corrupted and truncated archive
rejection, fresh-session `@package` auto-load, VM reduction, and generated C99 execution.
