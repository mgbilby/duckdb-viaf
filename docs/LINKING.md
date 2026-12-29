# Linking VIAF with `marc21`, `yorc`, and other registries

`duckdb-viaf` extracts the keys; DuckDB joins them. All examples below read
sorted Zstd Parquet caches with DuckDB's **`read_parquet(...)`** (not
`viaf_headings(...)` / `viaf_sources(...)`, which parse raw cluster XML).

## 1. Materialize sorted Zstd Parquet caches once

Raw `.xml.gz` dumps are sequential (gzip is not random-access). Stream a dump
once into sorted, row-grouped Zstd Parquet so repeated lookups in native DuckDB
*and* DuckDB-WASM read only the matching row groups via HTTP Range requests:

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

COPY (
  SELECT * FROM viaf_redirects('viaf-clusters-xml.gz')
  ORDER BY old_viaf_id
) TO 'viaf_redirects.parquet' (FORMAT PARQUET, COMPRESSION ZSTD, ROW_GROUP_SIZE 65536);
```

## 2. VIAF ↔ `yorc` (ORCID v3.0)

```sql
LOAD viaf;
LOAD yorc;

SELECT h.viaf_id,
       h.heading,
       s.local_id AS orcid,
       p.given_names,
       p.family_name
FROM read_parquet('viaf_headings.parquet') h
JOIN read_parquet('viaf_sources.parquet') s USING (viaf_id)
JOIN orcid_person('orcid_summaries.tar.gz', max_records := 1000) p
  ON p.orcid = orcid_normalize(s.local_id)
WHERE s.source_code = 'ORCID'
  AND h.match_key = viaf_match_key('Dvořák, Antonín');
```

## 3. VIAF ↔ `marc21` (LCNAF / catalog headings)

```sql
LOAD viaf;
LOAD marc21;

WITH catalog_agents AS (
  SELECT control_number,
         marc_subfield(fields, '100', 'a') AS heading,
         viaf_match_key(marc_subfield(fields, '100', 'a')) AS match_key
  FROM read_marc('catalogue.mrc')
  WHERE marc_subfield(fields, '100', 'a') IS NOT NULL
)
SELECT c.control_number,
       c.heading AS marc_heading,
       h.viaf_id,
       viaf_uri(h.viaf_id) AS viaf_uri,
       h.heading AS viaf_heading
FROM catalog_agents c
LEFT JOIN read_parquet('viaf_headings.parquet') h USING (match_key);
```

## 4. Resolving merged/redirected VIAF IDs

```sql
WITH RECURSIVE chain(old_id, cur_id, depth) AS (
  SELECT old_viaf_id, new_viaf_id, 1
  FROM read_parquet('viaf_redirects.parquet')
  UNION ALL
  SELECT c.old_id, r.new_viaf_id, c.depth + 1
  FROM chain c
  JOIN read_parquet('viaf_redirects.parquet') r
    ON r.old_viaf_id = c.cur_id
  WHERE c.depth < 16
)
SELECT old_id, cur_id AS canonical_viaf_id
FROM chain
QUALIFY row_number() OVER (PARTITION BY old_id ORDER BY depth DESC) = 1;
```

## 5. External source codes in `viaf_sources` / `viaf_links`

| `source_code` | Registry | Join key |
|---|---|---|
| `LC` | Library of Congress Name Authority File (LCNAF) | `local_id` (e.g. `n81033190`) |
| `DNB` | German National Library (GND) | `local_id` (e.g. `11852836X`) |
| `BNF` | Bibliothèque nationale de France | `local_id` |
| `ISNI` | International Standard Name Identifier | `local_id` (16-char compact form; strip spaces/hyphens before joining) |
| `ORCID` | ORCID | `orcid_normalize(local_id)` (via `yorc`) |
| `WKP` | Wikidata | Q-ID (`local_id`, e.g. `Q10912`), joins with OpenAlex/ROR `wikidata` links |
| `WIKIPEDIA` | Wikipedia | page slug from URL |
| `EXT` | Unrecognized URL without `CODE\|id` prefix | inspect `raw_id` / `uri` |

*(For `viaf_links.txt` dumps, rows already hold `viaf_id`, `source_code`,
`local_id`, and `uri` — convert to Parquet the same way as `viaf_sources`.)*
