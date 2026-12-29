# viaf — recipes

Worked SQL for common authority-control, cataloging, historian, and
bibliometrics workflows over VIAF bulk dumps (`viaf-clusters-xml` and
`viaf-links.txt`). The extension stays a pure offline crosswalk; everything
cross-record (matching headings, flattening redirect chains, joining to
`marc21` or `yorc`, caching to Parquet) is ordinary SQL shown here.

Most examples run directly from the repository root against the synthetic
fixtures in `test/data/` and are checked by
[`test/sql/viaf_recipes.test`](../test/sql/viaf_recipes.test). Examples that
require a remote dump, `httpfs`, or sibling extensions say so.

Column names and XML source paths are in [REFERENCE.md](REFERENCE.md).
Composition with `marc21`, `yorc`, and core extensions is in
[ECOSYSTEM.md](ECOSYSTEM.md), and deeper cross-registry join notes are in
[LINKING.md](LINKING.md).

## 1. Install and load

```sql
INSTALL viaf FROM community;
LOAD viaf;
```

A build from this repository has the extension linked into its shell
(`./build/release/duckdb`), so `LOAD` is not needed there. To load a locally
built loadable extension into a stock DuckDB shell:

```sql
-- start the shell with -unsigned (or SET allow_unsigned_extensions = true)
LOAD 'build/release/extension/viaf/viaf.duckdb_extension';
```

## 2. Validate, normalize, and audit VIAF IDs

Clean a column of mixed user-entered IDs, URLs, format suffixes, and bad
values while preserving unparseable rows for review:

```sql
SELECT raw,
       viaf_valid(raw)     AS valid,
       viaf_normalize(raw) AS viaf_id,
       viaf_uri(raw)       AS uri
FROM (VALUES
  ('50566653'),
  ('https://viaf.org/viaf/50566653/'),
  ('http://www.viaf.org/viaf/50566653/rdf.xml?lang=en#top'),
  ('viaf:50566653/viaf.jsonld'),
  ('050566653'),
  ('not-an-id')
) t(raw);
```

## 3. Profile a cluster XML dump

Check entity-type distribution, average authority-source coverage, and how many
clusters are redirects (add `max_records := 10000` when sampling a large dump):

```sql
SELECT name_type,
       count(*)                                  AS clusters,
       count(*) FILTER (WHERE redirect_to IS NOT NULL) AS redirects,
       sum(source_count)                         AS total_sources,
       sum(heading_count)                        AS total_headings,
       sum(work_count)                           AS total_works
FROM viaf_clusters('test/data/sample_clusters.xml')
GROUP BY ALL
ORDER BY clusters DESC, name_type;
```

On DuckDB v2.0, every file reader also supports lists of paths and virtual
columns (`filename`, `file_index`):

```sql
SELECT filename, count(*) AS clusters
FROM viaf_clusters(['test/data/sample_clusters.xml'])
GROUP BY filename;
```

## 4. Multilingual headings and NACO match-key lookup

Find all script/language variants for a cluster, or match an unnormalized
catalog heading against diacritic-folded `match_key`:

```sql
SELECT viaf_id, heading, languages, scripts, match_key
FROM viaf_headings('test/data/sample_clusters.xml')
WHERE match_key = viaf_match_key('Dvorak, Antonin, 1841-1904');
```

Detect homonyms or potential duplicate clusters sharing the exact same
`match_key`:

```sql
SELECT match_key,
       count(DISTINCT viaf_id)      AS cluster_count,
       list(DISTINCT viaf_id ORDER BY viaf_id) AS candidate_ids
FROM viaf_headings('test/data/sample_clusters.xml')
GROUP BY match_key
HAVING count(DISTINCT viaf_id) > 1;
```

## 5. Authority-source coverage and external ID crosswalk

Pivot or filter contributing authority codes (`LC`, `DNB`, `ISNI`, `ORCID`,
`WKP`, `WIKIPEDIA`) for a cluster — `<xLinks>` entries are included alongside
`<source>` entries:

```sql
SELECT viaf_id, source_code, local_id, nsid
FROM viaf_sources('test/data/sample_clusters.xml')
ORDER BY viaf_id, source_code, local_id;
```

Count clusters linked to each authority registry:

```sql
SELECT source_code, count(DISTINCT viaf_id) AS clusters
FROM viaf_sources('test/data/sample_clusters.xml')
GROUP BY source_code
ORDER BY clusters DESC, source_code;
```

## 6. Disambiguating homonyms with dates and associated works

Combine `viaf_clusters`, `viaf_headings`, and `viaf_works` to give reviewers
life dates alongside associated work titles when two clusters collide on name:

```sql
SELECT c.viaf_id,
       c.birth_date,
       c.death_date,
       h.heading,
       w.title
FROM viaf_clusters('test/data/sample_clusters.xml') c
JOIN viaf_headings('test/data/sample_clusters.xml') h
  ON h.viaf_id = c.viaf_id AND h.scripts = 'Latn'
LEFT JOIN viaf_works('test/data/sample_clusters.xml') w
  ON w.viaf_id = c.viaf_id
ORDER BY c.viaf_id;
```

## 7. Flattening merged / redirected VIAF IDs

Resolve single-hop and multi-hop `<redirect>` chains to their terminal
canonical cluster ID (capped at depth 16 to guard against cycles):

```sql
WITH RECURSIVE chain(old_id, cur_id, depth) AS (
  SELECT old_viaf_id, new_viaf_id, 1
  FROM viaf_redirects('test/data/sample_clusters.xml')
  UNION ALL
  SELECT c.old_id, r.new_viaf_id, c.depth + 1
  FROM chain c
  JOIN viaf_redirects('test/data/sample_clusters.xml') r
    ON r.old_viaf_id = c.cur_id
  WHERE c.depth < 16
)
SELECT old_id, cur_id AS canonical_viaf_id, depth
FROM chain
QUALIFY row_number() OVER (PARTITION BY old_id ORDER BY depth DESC) = 1
ORDER BY old_id;
```

## 8. Stream OCLC `viaf-links.txt(.gz)` TSV correspondence dumps

Parse OCLC's lightweight tab-separated links file (comments, blank lines, and
invalid IDs are skipped automatically):

```sql
SELECT source_code, count(*) AS links
FROM viaf_links('test/data/sample_links.txt')
GROUP BY source_code
ORDER BY links DESC, source_code;
```

Sample the first N valid links without reading the rest of a multi-gigabyte
dump:

```sql
SELECT viaf_id, source_code, local_id, uri
FROM viaf_links('test/data/sample_links.txt', max_records := 3);
```

## 9. Parse XML already held in a table column (lateral `_xml` twins)

When cluster XML lives in a staging table (or an `ATTACH`ed SQLite / Postgres
database), parse it inline with the `_xml` twins:

```sql
SELECT s.doc_id, h.viaf_id, h.heading, h.match_key
FROM (VALUES
  (1, '<VIAFCluster><viafID>50566653</viafID><mainHeadings><data><text>Dvořák, Antonín</text></data></mainHeadings></VIAFCluster>')
) s(doc_id, xml),
viaf_headings_xml(s.xml) h;
```

For a **single** very large XML row, pass it as a constant scalar subquery to
avoid DuckDB duplicating the XML string per output row (see
[REFERENCE.md](REFERENCE.md#memory-note-for-lateral-joins)):

```sql
SELECT h.* FROM viaf_headings_xml((SELECT xml FROM stage)) h;
```

## 10. Convert a remote `.gz` dump once into sorted Zstd Parquet

*(Requires `httpfs` for remote URLs; omit the URL and pass a local `.xml.gz`
path for offline ETL.)*

`gzip` is sequential, so stream the dump once into sorted, row-grouped Zstd
Parquet. Repeated lookups in native DuckDB *and* DuckDB-WASM then read only the
matching row groups via HTTP Range requests — zero full re-downloads and zero
OCLC `429` rate limits:

```sql
INSTALL httpfs; LOAD httpfs;
LOAD viaf;

COPY (
  SELECT * FROM viaf_headings('https://example.org/viaf-clusters-xml.gz')
  ORDER BY match_key, viaf_id
) TO 'viaf_headings.parquet' (FORMAT PARQUET, COMPRESSION ZSTD, ROW_GROUP_SIZE 65536);

COPY (
  SELECT * FROM viaf_sources('https://example.org/viaf-clusters-xml.gz')
  ORDER BY source_code, local_id
) TO 'viaf_sources.parquet' (FORMAT PARQUET, COMPRESSION ZSTD, ROW_GROUP_SIZE 65536);

COPY (
  SELECT * FROM viaf_redirects('https://example.org/viaf-clusters-xml.gz')
  ORDER BY old_viaf_id
) TO 'viaf_redirects.parquet' (FORMAT PARQUET, COMPRESSION ZSTD, ROW_GROUP_SIZE 65536);
```

Query the resulting Parquet caches with DuckDB's **`read_parquet(...)`** (not
`viaf_headings(...)` / `viaf_sources(...)`, which expect XML):

```sql
SELECT h.viaf_id, h.heading, s.local_id AS orcid
FROM read_parquet('viaf_headings.parquet') h
JOIN read_parquet('viaf_sources.parquet') s USING (viaf_id)
WHERE s.source_code = 'ORCID'
  AND h.match_key = viaf_match_key('Dvořák, Antonín');
```

## 11. Compose with `marc21` and `yorc`

*(Requires sibling extensions `marc21` and `yorc` — see
[LINKING.md](LINKING.md) for full examples.)*

```sql
-- Reconcile MARC 21 100$a personal-name headings against VIAF Parquet cache
LOAD viaf;
LOAD marc21;

SELECT m.control_number,
       marc_subfield(m.fields, '100', 'a') AS marc_heading,
       h.viaf_id,
       viaf_uri(h.viaf_id) AS viaf_uri
FROM read_marc('catalogue.mrc') m
LEFT JOIN read_parquet('viaf_headings.parquet') h
  ON h.match_key = viaf_match_key(marc_subfield(m.fields, '100', 'a'));
```

```sql
-- Enrich VIAF clusters carrying an ORCID xLink with yorc researcher profiles
LOAD viaf;
LOAD yorc;

SELECT h.viaf_id, h.heading, p.orcid, p.given_names, p.family_name
FROM read_parquet('viaf_headings.parquet') h
JOIN read_parquet('viaf_sources.parquet') s USING (viaf_id)
JOIN orcid_person('orcid_summaries.tar.gz', max_records := 1000) p
  ON p.orcid = orcid_normalize(s.local_id)
WHERE s.source_code = 'ORCID';
```

## 12. Export reconciliation review sheets

Write candidate matches to CSV, JSON, Parquet, or Excel (`excel` core
extension) for review in spreadsheets or data-cleaning tools such as OpenRefine:

```sql
COPY (
  SELECT viaf_id,
         viaf_uri(viaf_id) AS viaf_uri,
         heading,
         languages,
         scripts,
         match_key
  FROM viaf_headings('test/data/sample_clusters.xml')
  ORDER BY viaf_id, heading
) TO 'viaf_review.csv' (HEADER, DELIMITER ',');
```
