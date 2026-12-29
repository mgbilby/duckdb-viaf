# Contributing to duckdb-viaf

Keep pull requests small and tested: every behavior change needs a test.

Commits to the standalone production repositories (`mgbilby/duckdb-viaf`,
`duckdb/community-extensions`) must be authored as `mgbilby
<21131327+mgbilby@users.noreply.github.com>` and must not carry agent or tool
attribution of any kind.

## First build

Clone with submodules (`duckdb/` at `v2.0.1` and `extension-ci-tools/` at
`v2.0-cyanoptera`):

```sh
git clone --recurse-submodules https://github.com/mgbilby/duckdb-viaf.git
cd duckdb-viaf

GEN=ninja make release        # optimized build (x86-64-v2 EXTENSION profile)
GEN=ninja make debug          # assertions + symbols
```

`make release` produces `build/release/duckdb` (the shell with `viaf` linked
in), `build/release/test/unittest` (the sqllogictest runner) and
`build/release/extension/viaf/viaf.duckdb_extension`. A change to
`extension_config.cmake` requires `rm -rf build`.

## The fast loop: core tests

`src/core/` is dependency-free C++17 that never includes DuckDB headers.
`test/cpp/core_test.cpp` checks it directly:

```sh
make core_test          # -> viaf core_test: all assertions passed
make portability_check  # src/core + core_test with -Werror under installed compilers
```

Work on identifier parsing, XML extraction, or TSV parsing should iterate here
first, then wire changes into SQL in `src/viaf_extension.cpp`.

## The SQL loop: sqllogictests

```sh
make test
build/release/test/unittest "test/sql/viaf_clusters.test"
```

Conventions (matching `mgbilby/duckdb-yorc`):

- Header block: `# name:`, `# description:`, `# group: [viaf]`, then
  `require viaf`.
- Fixtures live in `test/data/`, referenced by relative path (the runner
  executes from the repository root).
- Keep fixtures strictly synthetic (MIT) and documented in `NOTICE`; do not
  commit third-party OCLC/VIAF bulk dump excerpts.
- Keep formatting consistent with `.clang-format` (`make format-check`).
- Any new function or column must be updated in `src/viaf_extension.cpp`,
  `docs/REFERENCE.md`, `README.md`, `description.yml`, and
  `test/sql/viaf_docs_examples.test`.

## DuckDB version compatibility

Every `#if VIAF_DUCKDB_V2` conditional lives in
`src/include/viaf/compat.hpp`. See [docs/DUCKDB2.md](docs/DUCKDB2.md).
