# Changelog

All notable changes to duckdb-viaf. Versions follow [Semantic Versioning](https://semver.org/);
the version is set in `description.yml` (`extension.version`) and
`CMakeLists.txt` (`project(... VERSION ...)`), and the release tag is `v<version>`.
A build from the tagged commit reports that tag as `extension_version` in
`duckdb_extensions()`; any other build reports the commit's short hash.

## [0.1.0]

Initial release of the unified, dependency-free C++17 scholarly authority and
metadata crosswalk extension (68 functions: 24 scalars, 23 streaming file
readers, 21 lateral `*_xml`/`*_json` twins), complementing `marc21`
(`mgbilby/duckdb-marc21`) and `yorc` (`mgbilby/duckdb-yorc`). Zero external
dependencies and zero live network calls.

### Added
- **VIAF:** `viaf_valid`, `viaf_normalize`, `viaf_uri`, `viaf_match_key`;
  `viaf_clusters`, `viaf_headings`, `viaf_sources`, `viaf_works`,
  `viaf_redirects`, `viaf_links` (+ `*_xml` twins except `viaf_links`).
- **ISNI (ISO 27729):** `isni_valid`, `isni_normalize`, `isni_uri`;
  `isni_records`, `isni_names`, `isni_sources`, `isni_creations` (+ `*_xml`
  twins).
- **ROR (Schema v2.0/v2.1 & legacy v1.0, Crockford Base32 ISO 7064 MOD 97-10):**
  `ror_valid`, `ror_normalize`, `ror_uri`, `ror_match_key`; streaming JSON
  array/NDJSON readers `ror_orgs`, `ror_names`, `ror_external_ids`,
  `ror_relationships`, `ror_locations`, `ror_domains` (+ `*_json` twins).
- **Scholarly metadata JSONL readers (+ `*_json` twins):**
  `crossref_works`, `crossref_authors`, `datacite_records`, `datacite_creators`,
  `s2ag_papers`, `openalex_works`.
- **OpenCitations Index CSV reader:** `opencitations_edges` with normalized
  `citing_doi` / `cited_doi`.
- **Scholarly ID scalars (`scholar_ids`):** `doi_valid`, `doi_normalize`,
  `doi_uri`, `oci_valid`, `omid_valid`, `pmid_valid`, `pmid_normalize`,
  `arxiv_normalize`, `issn_valid`, `issn_normalize`, `openalex_valid`,
  `openalex_normalize`, `openalex_abstract`.
- **Docs & tests:** `README.md`, `description.yml`, `NOTICE`, `vcpkg.json`,
  `.github/FUNDING.yml`, `.github/workflows/MainDistributionPipeline.yml`,
  `docs/{REFERENCE,RECIPES,LINKING,ECOSYSTEM,DUCKDB2}.md`, C++ `core_test`,
  synthetic fixtures in `test/data/`, and 9 sqllogictest suites in `test/sql/`.
