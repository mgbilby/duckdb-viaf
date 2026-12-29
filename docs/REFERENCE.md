# Function reference

Worked workflow recipes are in [RECIPES.md](RECIPES.md), cross-extension join
recipes in [LINKING.md](LINKING.md), composition boundaries in
[ECOSYSTEM.md](ECOSYSTEM.md), and DuckDB v1.5.x / v2.0 shims in
[DUCKDB2.md](DUCKDB2.md).

`duckdb-viaf` is an independent open-source project, not affiliated with,
endorsed by, or sponsored by OCLC or the VIAF Consortium. It makes no network
requests to OCLC or VIAF; it reads VIAF bulk dump files you already have (local
paths, `.gz`/`.zst` via DuckDB's `FileSystem`, globs, or remote URLs via
`httpfs`).

## General conventions

- **File readers** (`viaf_<section>(path)`): stream line-by-line in constant
  O(1) memory (`READ_BUF_BYTES = 64 KiB`, `MAX_RECORD_BYTES = 64 MiB` per
  line or multi-line cluster). Files open with
  `FileFlags::FILE_FLAGS_READ | FileCompressionType::AUTO_DETECT` (plain text,
  `.gz`, `.zst` where supported by the DuckDB build).
  - Named parameter: `max_records := N` (`BIGINT`, must be `>= 0`). Stops
    reading new records once `records_read >= max_records` (for `viaf_links`,
    counts valid parsed link rows; for XML readers, counts parsed
    `<VIAFCluster>` elements — note a single line containing multiple clusters
    flushes all clusters on that line before the next check).
  - Projection pushdown is enabled on every file reader (required on DuckDB
    v2.0 for `filename` and `file_index` virtual columns).
  - On DuckDB v2.0, `ViafRegisterReader` wraps each file reader with
    `TableFunctionMultiFileWrapper` (lists of paths, `filename` / `file_index`
    virtual columns, `union_by_name`, `hive_partitioning`).
  - On DuckDB v1.5.x, globs are expanded by `FileSystem::Glob(pattern)`.
- **Lateral XML twins** (`viaf_<section>_xml(xml)`): in-out table functions
  that parse XML strings held in a column (`SELECT h.* FROM raw_clusters r,
  viaf_headings_xml(r.xml) h`). `NULL` or blank inputs yield zero rows, so
  `SELECT * FROM viaf_clusters_xml(NULL)` returns an empty table with the exact
  schema. `viaf_links` reads tab-separated text (`viaf-links.txt`), so it has
  **no** `_xml` twin.
- **Dump-line prefix stripping:** cluster XML lines may be bare `<VIAFCluster>…</VIAFCluster>`
  or bulk-dump prefixed `<viaf_id>\t<ns1:VIAFCluster …>…</ns1:VIAFCluster>`. A
  leading UTF-8 BOM (`EF BB BF`) on a line is stripped. XML namespace prefixes
  such as `ns1:` are ignored via `LocalName()`.
- **Multi-line XML:** clusters spanning multiple lines accumulate until a line
  containing a closing `VIAFCluster>` (`</` or `/>`).
- **XML parser safety:** non-validating zero-dependency pull parser
  (`src/core/xml.cpp`). Decodes only the five predefined XML entities (`&amp;`,
  `&lt;`, `&gt;`, `&quot;`, `&apos;`) and numeric character references (`&#...;`,
  `&#x...;`). Comments, processing instructions, and `<!DOCTYPE ...>`
  declarations are skipped with zero custom entity expansion. Invalid or
  unsupported entity references, invalid numeric code points (`0`, surrogates,
  `> U+10FFFF`), and malformed tags throw `viaf: malformed cluster XML: ...`.
- **Null & list semantics:** empty or missing `VARCHAR` values are emitted as
  `NULL`. Multi-valued text columns (`nationalities`, `languages`, `sources`,
  `scripts`) are joined with `"; "`.
- **Column positions are stable:** future columns are appended at the end of
  each table schema.

## Memory note for lateral joins

As documented in `duckdb-yorc`'s [REFERENCE.md](https://github.com/mgbilby/duckdb-yorc/blob/main/docs/REFERENCE.md#memory-of-lateral-joins),
DuckDB plans `FROM stage s, viaf_headings_xml(s.xml) h` as a
duplicate-eliminated join when the outer table holds a single large XML row.
If scanning a single staged row with thousands of child rows, pass it as a
constant scalar subquery:

```sql
SELECT h.* FROM viaf_headings_xml((SELECT xml FROM stage)) h;
```

---

## Scalar functions (4)

| function | args | returns | behavior |
|---|---|---|---|
| `viaf_valid(id)` | `VARCHAR` | `BOOLEAN` | `true` iff `viaf_normalize(id)` succeeds (bare positive decimal digits, 1–22 chars, no leading zero, with optional accepted prefix/suffix below). `NULL` propagates as `NULL`. |
| `viaf_normalize(id)` | `VARCHAR` | `VARCHAR` | Trims whitespace; strips case-insensitive prefixes `https://viaf.org/viaf/`, `http://viaf.org/viaf/`, `https://www.viaf.org/viaf/`, `http://www.viaf.org/viaf/`, `viaf:`; strips `#fragment`, `?query`, trailing `/`, and suffixes `/viaf.xml`, `/rdf.xml`, `/marc21.xml`, `/justlinks.json`, `/viaf.jsonld`, `/viaf.json`. Returns bare decimal digits or `NULL` if invalid. |
| `viaf_uri(id)` | `VARCHAR` | `VARCHAR` | Returns `https://viaf.org/viaf/<canonical_id>`, or `NULL` if invalid. |
| `viaf_match_key(name)` | `VARCHAR` | `VARCHAR` | NACO-inspired dedup/join key: lowercases ASCII, folds common Latin-1 Supplement and Latin Extended-A/B diacritics (`æ→ae`, `œ→oe`, `ß→ss`, `þ→th`, `ř→r`, `á→a`, etc.), drops combining diacritical marks (`U+0300..U+036F`), removes ASCII apostrophes/backticks (`O'Brien → obrien`), converts other punctuation and Unicode spaces to spaces, preserves non-Latin scripts verbatim (Cyrillic, Greek, CJK, Arabic, Hebrew, etc.), trims and collapses whitespace. |

---

## Table functions (6 file readers + 5 lateral `_xml` twins)

Every XML table function exists in both `viaf_<section>(path [, max_records := N])`
and `viaf_<section>_xml(xml)` forms with identical columns. `viaf_links(path [, max_records := N])`
reads TSV and has no `_xml` twin.

### `viaf_clusters` / `viaf_clusters_xml` (11 columns)

One row per `<VIAFCluster>`.

| # | column | type | source / value |
|---|---|---|---|
| 1 | `viaf_id` | `VARCHAR` | `VIAFCluster/viafID` normalized via `NormalizeId` (raw text kept if non-numeric) |
| 2 | `name_type` | `VARCHAR` | first `nameType` outside `<mainHeadings>/<data>` (e.g. `Personal`, `Corporate`, `Geographic`, `UniformTitleWork`) |
| 3 | `birth_date` | `VARCHAR` | first `birthDate` text |
| 4 | `death_date` | `VARCHAR` | first `deathDate` text |
| 5 | `date_type` | `VARCHAR` | first `dateType` text (e.g. `lived`, `flourished`) |
| 6 | `nationalities` | `VARCHAR` | sorted unique `<nationalityOfEntity>...<text>` values, joined with `"; "` |
| 7 | `languages` | `VARCHAR` | sorted unique `<languageOfEntity>...<text>` values, joined with `"; "` |
| 8 | `source_count` | `BIGINT` | number of rows emitted for this cluster in `viaf_sources` (includes `<xLinks>`) |
| 9 | `heading_count` | `BIGINT` | number of rows emitted for this cluster in `viaf_headings` |
| 10 | `work_count` | `BIGINT` | number of rows emitted for this cluster in `viaf_works` |
| 11 | `redirect_to` | `VARCHAR` | normalized target `viafID` from `<redirect><viafID>`, or `NULL` |

### `viaf_headings` / `viaf_headings_xml` (8 columns)

One row per `<mainHeadings>/<data>` entry with non-empty `<text>`.

| # | column | type | source / value |
|---|---|---|---|
| 1 | `viaf_id` | `VARCHAR` | parent cluster's normalized `viaf_id` |
| 2 | `heading` | `VARCHAR` | `<text>` |
| 3 | `is_main` | `BOOLEAN` | `true` for `<mainHeadings>/<data>` entries |
| 4 | `name_type` | `VARCHAR` | heading `<nameType>` if present, else parent cluster's `name_type` |
| 5 | `sources` | `VARCHAR` | unique `<s>` values in document order, joined with `"; "` |
| 6 | `languages` | `VARCHAR` | unique `<l>` values in document order, joined with `"; "` |
| 7 | `scripts` | `VARCHAR` | unique `<script>` values in document order, joined with `"; "` |
| 8 | `match_key` | `VARCHAR` | `viaf_match_key(heading)` |

### `viaf_sources` / `viaf_sources_xml` (5 columns)

One row per `<sources>/<source>` element and per `<xLinks>/<xLink>` element.

| # | column | type | source / value |
|---|---|---|---|
| 1 | `viaf_id` | `VARCHAR` | parent cluster's normalized `viaf_id` |
| 2 | `source_code` | `VARCHAR` | prefix before `\|` for `CODE\|local_id`, or URL heuristic: `WKP` (`wikidata.org/`), `WIKIPEDIA` (`wikipedia.org/`), `ISNI` (`isni.org/`), `ORCID` (`orcid.org/`), `LC` (`id.loc.gov/`), `DNB` (`d-nb.info/gnd/`), `BNF` (`data.bnf.fr/`), else `EXT` |
| 3 | `local_id` | `VARCHAR` | value after `\|` or after the last `/` for recognized URLs, else raw text |
| 4 | `nsid` | `VARCHAR` | `nsid` attribute of `<source>`, or `NULL` (always `NULL` for `<xLink>`) |
| 5 | `raw_id` | `VARCHAR` | original element text verbatim |

### `viaf_works` / `viaf_works_xml` (3 columns)

One row per `<titles>/<work>` entry with non-empty `<title>` or `<text>`.

| # | column | type | source / value |
|---|---|---|---|
| 1 | `viaf_id` | `VARCHAR` | parent cluster's normalized `viaf_id` |
| 2 | `title` | `VARCHAR` | `<title>` text if present; otherwise `<text>` text |
| 3 | `sources` | `VARCHAR` | unique `<s>` values in document order, joined with `"; "` |

### `viaf_redirects` / `viaf_redirects_xml` (2 columns)

One row per `<redirect>` element with a non-empty `<viafID>`.

| # | column | type | source / value |
|---|---|---|---|
| 1 | `old_viaf_id` | `VARCHAR` | parent cluster's normalized `viaf_id` |
| 2 | `new_viaf_id` | `VARCHAR` | normalized target `viafID` inside `<redirect>` |

### `viaf_links` (4 columns, file reader only)

Reads tab-separated `viaf-links.txt` dumps (`<viaf_id_or_uri>\t<source_code|local_id_or_uri>`).
Blank lines, `#` comment lines, lines without a tab, and lines whose first
column fails `viaf_normalize` are skipped silently. If a third tab-separated
column is present, only the first two columns are read.

| # | column | type | source / value |
|---|---|---|---|
| 1 | `viaf_id` | `VARCHAR` | normalized VIAF ID from column 1 |
| 2 | `source_code` | `VARCHAR` | derived via the same `\|` / URL heuristic as `viaf_sources` |
| 3 | `local_id` | `VARCHAR` | local identifier derived from column 2 |
| 4 | `uri` | `VARCHAR` | column 2 verbatim |

## ISNI support

Offline ISO 27729 / ISNI-IA XML parsing and identifier validation (not
affiliated with ISNI-IA; zero live network calls; no bundled ISNI bulk data):

### ISNI scalars
- `isni_valid(id VARCHAR) -> BOOLEAN` — accepts spaces, hyphens, `isni:`, and `http(s)://[www.]isni.org/[isni/]` URLs; validates ISO/IEC 7064 MOD 11-2 check digit (`0-9` or `X`).
- `isni_normalize(id VARCHAR) -> VARCHAR` — compact uppercase 16-char form, or `NULL` if invalid.
- `isni_uri(id VARCHAR) -> VARCHAR` — `https://isni.org/isni/<16-char>`, or `NULL` if invalid.

### ISNI table functions & lateral `*_xml` twins
- `isni_records` / `isni_records_xml` — `isni`, `entity_type`, `status`, `birth_date`, `death_date`, `nationality`, `name_count`, `source_count`, `creation_count`, `merged_to` (10 cols)
- `isni_names` / `isni_names_xml` — `isni`, `name`, `name_type`, `is_preferred`, `script`, `match_key` (6 cols)
- `isni_sources` / `isni_sources_xml` — `isni`, `source_code`, `local_id`, `uri` (4 cols)
- `isni_creations` / `isni_creations_xml` — `isni`, `title`, `role`, `medium` (4 cols)

## ROR support (Schema v2.0/v2.1 & legacy v1.0)

Offline Research Organization Registry JSON array and NDJSON streaming reader
(zero live network calls; Crockford Base32 + ISO/IEC 7064:2003 MOD 97-10):

### ROR scalars
- `ror_valid(id VARCHAR) -> BOOLEAN`
- `ror_normalize(id VARCHAR) -> VARCHAR` — canonical 9-char lowercase ID, or `NULL`
- `ror_uri(id VARCHAR) -> VARCHAR` — `https://ror.org/<id>`, or `NULL`
- `ror_match_key(name VARCHAR) -> VARCHAR` — NACO-inspired diacritic-folding key

### ROR table functions & lateral `*_json` twins
- `ror_orgs` / `ror_orgs_json` — `ror_id`, `display_name`, `status`, `types`, `established`, `country_code`, `country_name`, `city`, `website`, `wikipedia`, `domains`, `created_date`, `modified_date`, `schema_version`, `name_count`, `external_id_count`, `relationship_count`, `location_count` (18 cols)
- `ror_names` / `ror_names_json` — `ror_id`, `name`, `types`, `lang`, `is_display`, `match_key` (6 cols)
- `ror_external_ids` / `ror_external_ids_json` — `ror_id`, `id_type`, `external_id`, `is_preferred` (4 cols)
- `ror_relationships` / `ror_relationships_json` — `ror_id`, `rel_type`, `related_ror_id`, `label` (4 cols)
- `ror_locations` / `ror_locations_json` — `ror_id`, `geonames_id`, `name`, `subdivision_code`, `subdivision_name`, `country_code`, `country_name`, `continent_code`, `continent_name`, `lat`, `lng` (11 cols)
- `ror_domains` / `ror_domains_json` — `ror_id`, `domain` (2 cols)

## Scholarly metadata, citations & `scholar_ids`

### Scalars
- `doi_valid(id)`, `doi_normalize(id)`, `doi_uri(id)`
- `oci_valid(id)`, `omid_valid(id)`
- `pmid_valid(id)`, `pmid_normalize(id)`
- `arxiv_normalize(id)`
- `issn_valid(id)`, `issn_normalize(id)`
- `openalex_valid(id)`, `openalex_normalize(id)`, `openalex_abstract(inv_idx_json)`

### Table functions (`max_records := N`, `.gz`/`.zst`, globs, `httpfs`)
- `crossref_works` / `crossref_works_json` (13 cols) — `doi`, `title`, `work_type`, `container_title`, `issn`, `published_year`, `publisher`, `author_count`, `reference_count`, `is_referenced_by_count`, `orcids`, `ror_ids`, `license_url`
- `crossref_authors` / `crossref_authors_json` (7 cols) — `doi`, `seq`, `given`, `family`, `orcid`, `affiliation`, `ror_id`
- `datacite_records` / `datacite_records_json` (11 cols) — `doi`, `title`, `resource_type`, `publication_year`, `publisher`, `state`, `creator_count`, `orcids`, `ror_ids`, `related_dois`, `url`
- `datacite_creators` / `datacite_creators_json` (9 cols) — `doi`, `seq`, `name`, `name_type`, `given`, `family`, `orcid`, `affiliation`, `ror_id`
- `s2ag_papers` / `s2ag_papers_json` (13 cols) — `corpus_id`, `paper_id`, `doi`, `pmid`, `arxiv_id`, `title`, `venue`, `year`, `citation_count`, `reference_count`, `influential_citation_count`, `is_open_access`, `author_count`
- `openalex_works` / `openalex_works_json` (12 cols) — `openalex_id`, `doi`, `title`, `work_type`, `publication_year`, `cited_by_count`, `is_oa`, `primary_source`, `issn`, `orcids`, `ror_ids`, `abstract`
- `opencitations_edges` (9 cols, CSV file reader only) — `oci`, `citing`, `cited`, `citing_doi`, `cited_doi`, `creation`, `timespan`, `journal_sc`, `author_sc`
