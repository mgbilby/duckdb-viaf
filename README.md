# duckdb-viaf

[![DOI](https://zenodo.org/badge/DOI/10.5281/zenodo.25807059.svg)](https://doi.org/10.5281/zenodo.25807059)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
![GitHub Release](https://img.shields.io/github/v/release/mgbilby/duckdb-viaf)
![GitHub Actions Workflow Status](https://img.shields.io/github/actions/workflow/status/mgbilby/duckdb-viaf/.github%2Fworkflows%2FMainDistributionPipeline.yml)
[![DuckDB](https://img.shields.io/static/v1?label=duckdb&message=v2.0.1&color=blue)](https://github.com/duckdb/duckdb/releases)
[![Community downloads per week](https://img.shields.io/badge/dynamic/json?url=https%3A%2F%2Fcommunity-extensions.duckdb.org%2Fdownloads-last-week.json&query=%24.viaf&label=downloads%2Fweek&color=brightgreen)](https://duckdb.org/community_extensions/download_metrics)
[![Total downloads](https://img.shields.io/badge/dynamic/json?url=https%3A%2F%2Fraw.githubusercontent.com%2Fmgbilby%2Fduckdb-viaf%2Fmain%2Fstats%2Ftotal-downloads.json&query=%24.viaf&label=downloads%2Ftotal&color=blue)](https://duckdb.org/community_extensions/download_metrics)

Streaming, dependency-free C++17 **DuckDB Community Extension** for querying
Virtual International Authority File (VIAF) bulk dumps directly as typed
relational tables. Along with VIAF, a broader ecosystem of academic Linked Open Identifiers and aggregators are supported, including ISNI, ROR, Crossref, DataCite, S2AG, OpenAlex, OpenCitations, and Scholar Ids. 

This extension works well in combination with **`marc21`** (`mgbilby/duckdb-marc21`) and
**`yorc`** (`mgbilby/duckdb-yorc`).

| area | coverage | functions |
|---|---|---|
| **Identifiers** | validate, canonicalize, build HTTPS URIs, and compute NACO-inspired diacritic-folding match keys | `viaf_valid`, `viaf_normalize`, `viaf_uri`, `viaf_match_key` |
| **Cluster XML** | stream native `<VIAFCluster>` dumps (local, `.gz`/`.zst`, globs, `httpfs` URLs) with projection pushdown and `max_records := N` | `viaf_clusters`, `viaf_headings`, `viaf_sources`, `viaf_works`, `viaf_redirects` |
| **Links TSV** | stream OCLC's tab-separated `viaf-links.txt(.gz)` correspondence dumps | `viaf_links` |
| **Lateral XML** | parse `<VIAFCluster>` XML strings already held in a DuckDB column | `viaf_clusters_xml`, `viaf_headings_xml`, `viaf_sources_xml`, `viaf_works_xml`, `viaf_redirects_xml` |
| **ISNI** | ISO 27729 / ISO 7064 MOD 11-2 scalars + offline ISNI-IA XML readers & lateral `_xml` twins | `isni_valid`, `isni_normalize`, `isni_uri`, `isni_records`, `isni_names`, `isni_sources`, `isni_creations` (+ `*_xml`) |
| **ROR** | Crockford Base32 ISO 7064 MOD 97-10 scalars + streaming Schema v2.0/v2.1 & v1.0 JSON array/NDJSON readers & lateral `*_json` twins | `ror_valid`, `ror_normalize`, `ror_uri`, `ror_match_key`, `ror_orgs`, `ror_names`, `ror_external_ids`, `ror_relationships`, `ror_locations`, `ror_domains` (+ `*_json`) |
| **Scholarly JSON** | Offline Crossref, DataCite CC0, Semantic Scholar (S2AG), and OpenAlex JSONL readers + lateral `*_json` twins | `crossref_works`, `crossref_authors`, `datacite_records`, `datacite_creators`, `s2ag_papers`, `openalex_works` (+ `*_json`) |
| **OpenCitations** | Stream OC Index CSV citation edges with normalized `citing_doi` / `cited_doi` | `opencitations_edges` |
| **Scholarly IDs** | DOI, OCI, OMID, PMID, arXiv, ISSN, OpenAlex ID validators/normalizers + abstract reconstruction | `doi_valid`, `doi_normalize`, `doi_uri`, `oci_valid`, `omid_valid`, `pmid_valid`, `pmid_normalize`, `arxiv_normalize`, `issn_valid`, `issn_normalize`, `openalex_valid`, `openalex_normalize`, `openalex_abstract` |

Full documentation in [`docs/REFERENCE.md`](docs/REFERENCE.md).

- Pure C++17 with zero external dependencies (no `libxml2`, no `zlib`, no `OpenSSL`, no `vcpkg`)
- Constant-memory streaming over DuckDB's `FileSystem` (`FileCompressionType::AUTO_DETECT`)
- Non-validating XML pull parser (ignores namespace prefixes, skips `DOCTYPE` / comments / PIs) + strict RFC 8259 JSON parser (depth-capped)
- Pure offline crosswalk: zero network requests to OCLC, VIAF, ISNI-IA, ROR, Crossref, DataCite, Semantic Scholar, OpenAlex, or OpenCitations

Current status: **0.1.0** — built and tested against DuckDB `v2.0.1` (68 functions: VIAF + ISNI + ROR + Crossref + DataCite + S2AG + OpenAlex + OpenCitations + `scholar_ids`).

## Installation

Once published to DuckDB Community Extensions:

```sql
INSTALL viaf FROM community;
LOAD viaf;
```

## Quick start

```sql
-- 1. Validate, normalize, build canonical URIs, and compute match keys
SELECT viaf_valid('https://viaf.org/viaf/50566653/');          -- true
SELECT viaf_normalize('https://viaf.org/viaf/50566653/rdf.xml'); -- 50566653
SELECT viaf_uri('viaf:50566653');                                -- https://viaf.org/viaf/50566653
SELECT viaf_match_key('Dvořák, Antonín, 1841-1904');             -- dvorak antonin 1841 1904

-- 2. Stream native VIAF cluster XML dumps (local, .gz/.zst, globs, or httpfs URLs)
SELECT viaf_id, name_type, birth_date, death_date, source_count, redirect_to
FROM viaf_clusters('test/data/sample_clusters.xml')
ORDER BY viaf_id;

-- 3. Preferred/variant headings, source IDs, works, and redirects
SELECT viaf_id, heading, scripts, match_key
FROM viaf_headings('test/data/sample_clusters.xml')
WHERE scripts = 'Latn';

SELECT viaf_id, source_code, local_id
FROM viaf_sources('test/data/sample_clusters.xml')
WHERE source_code IN ('LC', 'WKP', 'ORCID')
ORDER BY source_code;

SELECT viaf_id, title, sources FROM viaf_works('test/data/sample_clusters.xml');
SELECT old_viaf_id, new_viaf_id FROM viaf_redirects('test/data/sample_clusters.xml');

-- 4. Stream OCLC's tab-separated viaf-links.txt(.gz) dump
SELECT viaf_id, source_code, local_id, uri
FROM viaf_links('test/data/sample_links.txt', max_records := 2);

-- 5. Lateral _xml twins for XML already held in a table column
SELECT r.id, h.heading, h.match_key
FROM raw_clusters r, viaf_headings_xml(r.xml) h;
```

Every example on this page runs as a test on the synthetic fixtures in `test/data/` (`test/sql/viaf_docs_examples.test`).

## Scope

`duckdb-viaf` is a pure offline crosswalk between VIAF bulk dumps and SQL
tables. It reads dump files you already have and makes **no** live API requests
to OCLC or VIAF.

> **Not affiliated with OCLC / VIAF.** `duckdb-viaf` is an independent
> open-source project. It is not affiliated with, endorsed by, or sponsored by
> OCLC or the VIAF Consortium.

## Why this complements `marc21` and `yorc`

| Dump / Format | Extension |
|---|---|
| VIAF `MARC 21` clusters (ISO 2709 & MARCXML) | **`marc21`** (`mgbilby/duckdb-marc21`) |
| ORCID v3.0 XML/JSON & Public Data File dumps | **`yorc`** (`mgbilby/duckdb-yorc`) |
| **VIAF native Cluster XML & `viaf-links.txt` TSV** | **`viaf`** (this extension) |

All three share the same offline, dependency-free C++17 architecture and DuckDB
v1.5.x / v2.0 `compat.hpp` shim pattern.

## Functions

### Table functions

The five cluster XML sections each come in two forms with identical columns:
`viaf_<section>(path [, max_records := N])` reads files, globs, `.gz`/`.zst`
archives, and `httpfs` URLs; `viaf_<section>_xml(xml)` parses XML strings (for
example a column in a lateral join). `viaf_links` reads TSV and has no `_xml`
twin.

| table function | rows | cols |
|---|---|---|
| `viaf_clusters` / `viaf_clusters_xml` | one row per `<VIAFCluster>` (`viaf_id`, `name_type`, dates, nationalities, languages, counts, `redirect_to`) | 11 |
| `viaf_headings` / `viaf_headings_xml` | `<mainHeadings>/<data>` preferred/variant headings with `sources`, `languages`, `scripts`, `match_key` | 8 |
| `viaf_sources` / `viaf_sources_xml` | `<sources>/<source>` (with `nsid`) and `<xLinks>/<xLink>` external identifiers | 5 |
| `viaf_works` / `viaf_works_xml` | `<titles>/<work>` titles (`<title>` with `<text>` fallback) and sources | 3 |
| `viaf_redirects` / `viaf_redirects_xml` | `<redirect>` old → new merged cluster ID pairs | 2 |
| `viaf_links` *(file reader only)* | OCLC `viaf-links.txt(.gz)` TSV correspondence rows (`viaf_id`, `source_code`, `local_id`, `uri`) | 4 |
| `isni_records` / `isni_records_xml` | one row per `<ISNIAssigned>` / `<ISNIUnassigned>` record (`isni`, `entity_type`, `status`, dates, `nationality`, counts, `merged_to`) | 10 |
| `isni_names` / `isni_names_xml` | `<personalName>` / `<organisationName>` entries with `is_preferred`, `script`, and `match_key` | 6 |
| `isni_sources` / `isni_sources_xml` | `<sources>` and `<externalInformation>` linked source IDs and URIs | 4 |
| `isni_creations` / `isni_creations_xml` | `<titleOfWork>` associated creative works (`title`, `role`, `medium`) | 4 |
| `ror_orgs` / `ror_orgs_json` | ROR Schema v2.0/v2.1 & v1.0 organization summary (`ror_id`, `display_name`, `status`, `types`, `established`, location, counts) | 18 |
| `ror_names` / `ror_names_json` | ROR names, aliases, acronyms, labels with `is_display` and `match_key` | 6 |
| `ror_external_ids` / `ror_external_ids_json` | ROR external ID crosswalks (`isni`, `fundref`, `grid`, `wikidata`) | 4 |
| `ror_relationships` / `ror_relationships_json` | ROR `parent`/`child`/`related`/`predecessor`/`successor` links | 4 |
| `ror_locations` / `ror_locations_json` | ROR GeoNames locations with coordinates | 11 |
| `ror_domains` / `ror_domains_json` | ROR web domains | 2 |
| `crossref_works` / `crossref_works_json` | Crossref work JSONL/API objects (`doi`, `title`, `work_type`, `container_title`, `issn`, `published_year`, `publisher`, counts, `orcids`, `ror_ids`, `license_url`) | 13 |
| `crossref_authors` / `crossref_authors_json` | Exploded Crossref author rows (`doi`, `seq`, `given`, `family`, `orcid`, `affiliation`, `ror_id`) | 7 |
| `datacite_records` / `datacite_records_json` | DataCite CC0 JSONL/API records (`doi`, `title`, `resource_type`, `publication_year`, `publisher`, `state`, `creator_count`, `orcids`, `ror_ids`, `related_dois`, `url`) | 11 |
| `datacite_creators` / `datacite_creators_json` | Exploded DataCite creator rows (`doi`, `seq`, `name`, `name_type`, `given`, `family`, `orcid`, `affiliation`, `ror_id`) | 9 |
| `s2ag_papers` / `s2ag_papers_json` | Semantic Scholar S2AG `papers` JSONL (`corpus_id`, `paper_id`, `doi`, `pmid`, `arxiv_id`, `title`, `venue`, `year`, citation/ref/influential counts, `is_open_access`, `author_count`) | 13 |
| `openalex_works` / `openalex_works_json` | OpenAlex work JSONL/API records (`openalex_id`, `doi`, `title`, `work_type`, `publication_year`, `cited_by_count`, `is_oa`, `primary_source`, `issn`, `orcids`, `ror_ids`, `abstract`) | 12 |
| `opencitations_edges` *(file reader only)* | OpenCitations Index CSV (`oci`, `citing`, `cited`, `citing_doi`, `cited_doi`, `creation`, `timespan`, `journal_sc`, `author_sc`) | 9 |

### Scalar functions

| scalar | returns |
|---|---|
| `viaf_valid(id)` | `BOOLEAN`: valid bare decimal ID (1–22 digits, no leading zero), `viaf:<id>`, or `http(s)://(www.)viaf.org/viaf/<id>` URL |
| `viaf_normalize(id)` | `VARCHAR`: bare decimal cluster ID, or `NULL`; strips `http(s)://(www.)viaf.org/viaf/`, `viaf:`, `#fragment`, `?query`, trailing `/`, and `/viaf.xml`, `/rdf.xml`, `/marc21.xml`, `/justlinks.json`, `/viaf.jsonld`, `/viaf.json` |
| `viaf_uri(id)` | `VARCHAR`: `https://viaf.org/viaf/<id>`, or `NULL` |
| `viaf_match_key(name)` | `VARCHAR`: NACO-inspired diacritic-folding match key for cross-joining VIAF, `marc21`, and `yorc` |
| `isni_valid(id)` | `BOOLEAN`: valid ISO 27729 ISNI (ISO/IEC 7064 MOD 11-2 check digit, bare, spaced, hyphenated, `isni:`, or URL) |
| `isni_normalize(id)` | `VARCHAR`: compact uppercase 16-char ISNI (e.g. `0000000121032683`), or `NULL` |
| `isni_uri(id)` | `VARCHAR`: `https://isni.org/isni/<16-char>`, or `NULL` |
| `ror_valid(id)` / `ror_normalize(id)` / `ror_uri(id)` | ROR Crockford Base32 ISO 7064 MOD 97-10 validator, lowercase 9-char ID, and `https://ror.org/<id>` URI |
| `ror_match_key(name)` | Diacritic-folding institution match key |
| `doi_valid(id)` / `doi_normalize(id)` / `doi_uri(id)` | DOI validation, lowercase bare `10.<reg>/<suffix>`, and `https://doi.org/<norm>` URI |
| `oci_valid(id)` / `omid_valid(id)` | OpenCitations Identifier (`[oci:]<d>-<d>`) and Meta ID (`[omid:]<prefix>/<digits>`) validators |
| `pmid_valid(id)` / `pmid_normalize(id)` | PubMed ID validator & normalizer (strips `pmid:`, `pubmed:`, PubMed URLs) |
| `arxiv_normalize(id)` | Modern `YYMM.NNNN[N][vN]` and legacy `<cat>/YYMMNNN[vN]` arXiv ID normalizer |
| `issn_valid(id)` / `issn_normalize(id)` | ISO 3297 MOD 11 ISSN validator & canonical `XXXX-XXXX` formatter |
| `openalex_valid(id)` / `openalex_normalize(id)` | OpenAlex ID validator & uppercase compact normalizer (`W...`, `A...`, `S...`, `I...`, etc.) |
| `openalex_abstract(inv_idx_json)` | Plain-text abstract reconstructed from OpenAlex `abstract_inverted_index` JSON |

Every column, type, XML source path, and edge case is documented in
[`docs/REFERENCE.md`](docs/REFERENCE.md).

## Remote (`httpfs`) streaming vs. fast in-situ Parquet lookups

- **One-pass ETL over remote `.gz` dumps:** `gzip` is sequential (not
  seekable), so `viaf_clusters('https://.../viaf-clusters-xml.gz')` streams
  the dump in constant O(1) memory without saving the raw archive locally.
- **Fast repeated lookups (native DuckDB *and* DuckDB-WASM):** convert once to
  sorted, row-grouped Zstd Parquet, then query with DuckDB's
  **`read_parquet(...)`** (HTTP Range requests, zero full downloads, zero OCLC
  `429` rate limits):

```sql
LOAD viaf;

COPY (
  SELECT * FROM viaf_headings('viaf-clusters-xml.gz')
  ORDER BY match_key, viaf_id
) TO 'viaf_headings.parquet' (FORMAT PARQUET, COMPRESSION ZSTD, ROW_GROUP_SIZE 65536);

COPY (
  SELECT * FROM viaf_sources('viaf-clusters-xml.gz')
  ORDER BY source_code, local_id
) TO 'viaf_sources.parquet' (FORMAT PARQUET, COMPRESSION ZSTD, ROW_GROUP_SIZE 65536);

-- Query the converted Parquet caches directly with read_parquet():
SELECT h.viaf_id, h.heading, s.local_id AS orcid
FROM read_parquet('viaf_headings.parquet') h
JOIN read_parquet('viaf_sources.parquet') s USING (viaf_id)
WHERE s.source_code = 'ORCID'
  AND h.match_key = viaf_match_key('Dvořák, Antonín');
```

See [`docs/LINKING.md`](docs/LINKING.md) for cross-joins with `marc21` and
`yorc`, plus recursive redirect resolution.

## Documentation

| document | what it holds |
|---|---|
| [docs/REFERENCE.md](docs/REFERENCE.md) | every function and column, XML source paths, parser safety, `max_records`, lateral-join memory note |
| [docs/RECIPES.md](docs/RECIPES.md) | numbered workflow recipes: ID audits, profiling, multilingual headings, homonym disambiguation, redirects, TSV links, Parquet caches, `marc21`/`yorc` joins |
| [docs/LINKING.md](docs/LINKING.md) | Parquet cache conversion and cross-extension SQL recipes (`viaf` ↔ `yorc` ↔ `marc21` ↔ Wikidata/ISNI/LCNAF/GND) |
| [docs/ECOSYSTEM.md](docs/ECOSYSTEM.md) | what `viaf` owns and the core/community extensions it composes with |
| [docs/DUCKDB2.md](docs/DUCKDB2.md) | DuckDB v1.5.x and v2.0 compatibility shims in `viaf/compat.hpp` |
| [CONTRIBUTING.md](CONTRIBUTING.md), [CHANGELOG.md](CHANGELOG.md) | build/test loops, conventions, release notes |
| [NOTICE](NOTICE) | specifications, non-affiliation statement, synthetic test-data provenance |

## DuckDB versions

Targets **DuckDB v2.0.1 and v1.5.x** through `src/include/viaf/compat.hpp`. On
DuckDB v2.0 the file readers are multi-file readers (lists of paths,
`filename` / `file_index` virtual columns, `union_by_name`,
`hive_partitioning`). See [`docs/DUCKDB2.md`](docs/DUCKDB2.md).

## Building

### Managing dependencies

Pure C++17 with no external dependencies — no vcpkg setup is needed.

### Standalone core tests (no DuckDB required)

```sh
make core_test          # g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror
make portability_check  # checks installed compilers (g++, clang++, cross targets)
```

### Full DuckDB extension build

```sh
git clone --recurse-submodules https://github.com/mgbilby/duckdb-viaf.git
cd duckdb-viaf
GEN=ninja make release
make test
```

This builds:
- `build/release/duckdb`: the DuckDB shell with `viaf` linked in
- `build/release/test/unittest`: DuckDB's sqllogictest runner
- `build/release/extension/viaf/viaf.duckdb_extension`: the loadable extension binary

## Cleanliness

C++ formatting follows DuckDB's style in [`.clang-format`](.clang-format):

```sh
make format-check
make format
```

## Data and license

The synthetic fixtures in `test/data/` (`sample_clusters.xml`,
`sample_links.txt`, `sample_isni.xml`, `sample_ror_v2.json`,
`sample_crossref.jsonl`, `sample_datacite.jsonl`, `sample_s2ag.jsonl`,
`sample_openalex.jsonl`, `sample_opencitations.csv`) were written by hand for
this repository; see [`NOTICE`](NOTICE).

The extension is MIT licensed — see [`LICENSE`](LICENSE).

This repository is based on https://github.com/duckdb/extension-template.
