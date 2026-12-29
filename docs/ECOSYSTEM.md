# Niche and composition in the DuckDB ecosystem

`viaf` occupies one niche: **VIAF bulk dumps (native cluster XML and
`viaf-links.txt` TSV) as relational SQL tables**. It knows VIAF cluster
identifiers, dump-line prefixes, `<mainHeadings>`, `<sources>` / `<xLinks>`,
`<titles>/<work>`, `<redirect>` chains, and a NACO-inspired diacritic-folding
match key. Everything else is left to DuckDB core or sibling extensions,
mirroring [`mgbilby/duckdb-yorc`](https://github.com/mgbilby/duckdb-yorc) and
[`mgbilby/duckdb-marc21`](https://github.com/mgbilby/duckdb-marc21).

## What `viaf` owns

- **VIAF identifier rules:** `viaf_valid`, `viaf_normalize`, `viaf_uri`.
- **NACO-inspired match key:** `viaf_match_key` (zero-dependency UTF-8 Latin
  diacritic folding, apostrophe elision, non-Latin script preservation).
- **Zero-dependency streaming XML parser & dump readers:** `viaf_clusters`,
  `viaf_headings`, `viaf_sources`, `viaf_works`, `viaf_redirects`, and their
  lateral `_xml` twins.
- **TSV correspondence reader:** `viaf_links` for `viaf-links.txt(.gz)`.
- **Offline safety:** zero live HTTP requests to OCLC/VIAF, zero DTD/custom
  entity expansion, zero external C dependencies (`no libxml2`, `no zlib`,
  `no OpenSSL`, `no vcpkg`).

## What `viaf` deliberately does not rebuild

| generic capability | use jointly | how it composes with `viaf` |
|---|---|---|
| MARC 21 / ISO 2709 / MARCXML | `marc21` (community) | read VIAF MARC 21 dumps (`read_marc`, `read_marcxml`) and catalog records; join on `LC`/`DNB`/`BNF`/`ISNI` or `marc_naco` / `viaf_match_key` ([LINKING.md](LINKING.md)) |
| ORCID v3.0 XML/JSON & dumps | `yorc` (community) | join `viaf_sources` / `viaf_links` (`source_code = 'ORCID'`) against `orcid_person`, `orcid_works`, `orcid_affiliations` |
| HTTP(S) and S3 reading | `httpfs` (core) | stream remote `.xml.gz` / `viaf-links.txt.gz` dumps once, or query converted Zstd Parquet files directly via HTTP Range requests |
| Caching remote reads | `cache_httpfs` (community) | repeated exploratory queries over remote Parquet caches |
| Sorted columnar caching | `parquet` (core) | convert raw gzip dumps once into sorted, row-grouped Zstd Parquet for millisecond random-access lookups in native DuckDB and DuckDB-WASM |
| Full-text heading search | `fts` (core) | index `heading` / `title` columns from materialized or Parquet tables |
| Locale-aware sorting | `icu` (core) | sort multilingual headings with `ORDER BY ... COLLATE` |
| Fuzzy name matching | `jaro_winkler_similarity`, `levenshtein` (core); `rapidfuzz` (community) | rank candidate clusters when `match_key` doesn't match exactly |
| Graph queries & redirects | `duckpgq` (community) | traverse `<redirect>` chains and cross-authority identity graphs |
| Generic XML | `webbed` (community) | XML formats that are not VIAF `<VIAFCluster>` records |
| Archives other than single `.gz`/`.zst` | `zipfs` (community) | read entries inside `.zip` bundles if needed |
| Spreadsheets | `excel` (core) | load name/ID lists with `read_xlsx`, export reconciliation sheets with `COPY ... (FORMAT xlsx)` |
| Databases | `postgres`, `sqlite`, `mysql` (core) | `ATTACH` a database containing raw `<VIAFCluster>` XML and parse via `viaf_*_xml(col)` |
| Calling OCLC's live API | `http_client` (community), or an external app | `viaf` contains no network code; live API rate limits (`HTTP 429`), authentication, and policy stay outside the extension |

## What stays out

- **Live VIAF API clients.** OCLC's VIAF API is heavily rate-limited (`429`)
  and belongs in applications, not in a dump crosswalk.
- **Third-party authority dumps.** Wikidata, OpenAlex, ROR, ISNI, LCNAF, GND,
  and BnF publish their own files and licenses; `viaf` extracts the link keys
  and [LINKING.md](LINKING.md) shows the SQL joins.
- **Language wrappers.** Python/Rust/JS bindings follow separate release
  cadences; this extension stays pure C++17, SQL, tests, and docs.
