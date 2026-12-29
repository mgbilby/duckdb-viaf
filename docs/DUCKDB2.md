# duckdb-viaf on DuckDB v2.0

Every DuckDB API conditional in `duckdb-viaf` lives in
[`src/include/viaf/compat.hpp`](../src/include/viaf/compat.hpp) (mirroring
`mgbilby/duckdb-yorc`), plus a single `if(COMMAND duckdb_extension_statically_link)`
guard in [`extension_config.cmake`](../extension_config.cmake). The binding
layer (`src/viaf_extension.cpp`) is written once against those shims.

## What `compat.hpp` covers

| v1.5.x | v2.0 | shim |
|---|---|---|
| bind callbacks take `vector<string> &names` | `vector<Identifier> &names` | `ViafBindNames` (deduced from `table_function_bind_t`) |
| `string` identifier | `Identifier(name)` | `ViafName` |
| `FlatVector::GetData<T>` is writable | returns `const T *`; writes use `GetDataMutable` | `ViafFlatData<T>` |
| `UnaryExecutor::ExecuteWithNulls` | removed; callback returns `optional<T>` | `ViafUnaryWithNulls` |
| `DataChunk::SetCardinality` | deprecated; vectors carry their own size | `ViafSetCardinality` → `SetChildCardinality` |
| scalars may throw freely | throwing scalars must call `SetFallible()` | `ViafRegisterScalar(…, fallible)` |
| readers expand globs themselves | multi-file framework wraps a single-file reader | `ViafRegisterReader`, `ViafReaderGlobsItself` |
| `TableFunction::named_parameters` map | typed keyword arguments on the signature, forwarded by the multi-file wrapper | `ViafAddNamedParameter` |
| extensions loaded by config are linked | only extensions named by `duckdb_extension_statically_link()` are linked | `extension_config.cmake` guard |

All six file readers set `projection_pushdown = true` on both versions because
DuckDB v2.0 exposes `filename` and `file_index` virtual columns only on scans
that declare projection pushdown.

Detection uses `DUCKDB_MAJOR_VERSION >= 2`, falling back to
`__has_include("duckdb/common/multi_file/table_function_multi_file.hpp")`
(`duckdb/common/identifier.hpp` is not a usable signal because v1.5.6
backported it).

## What users get on DuckDB v2.0

The `viaf_*` file readers become multi-file readers automatically:

- list of paths (`viaf_clusters(['part1.xml.gz', 'part2.xml.gz'])`)
- `filename` and `file_index` virtual columns
- `union_by_name` and `hive_partitioning` options
- multi-file scheduling across threads (each individual file remains single-threaded streaming)

Results and schemas are otherwise identical on v1.5.x and v2.0.

## Pre-Haswell CPUs on Linux amd64

`Makefile` sets `EXT_FLAGS ?= -DDUCKDB_OPTIMIZATION_PROFILE=EXTENSION`
(matching `mgbilby/duckdb-marc21`) so Linux amd64 builds target `x86-64-v2`
instead of DuckDB 2.0's default CLI `-march=x86-64-v3`.
