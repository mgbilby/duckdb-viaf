#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace viaf {

//! Normalizes a DOI to lowercase bare form (`10.<registrant>/<suffix>`).
//! Strips whitespace, `doi:`, and `http(s)://[dx.]doi.org/` URL prefixes.
bool NormalizeDoi(std::string_view input, std::string &out);

//! Returns true if input is a syntactically valid DOI.
bool IsValidDoi(std::string_view input);

//! Builds the canonical HTTPS DOI URI (`https://doi.org/<normalized>`).
bool CanonicalDoiUri(std::string_view input, std::string &out);

//! Validates an OpenCitations Identifier (`[oci:]<digits>-<digits>`).
bool IsValidOci(std::string_view input);

//! Validates an OpenCitations Meta Identifier (`[omid:]<prefix>/<alnum>`, e.g.
//! `omid:br/06101234`, `omid:ra/06101`, `br/06101234`).
bool IsValidOmid(std::string_view input);

//! Normalizes a PubMed ID (`[pmid:|pubmed:]<digits>` or PubMed URL).
bool NormalizePmid(std::string_view input, std::string &out);

//! Returns true if input is a valid PubMed ID.
bool IsValidPmid(std::string_view input);

//! Normalizes an arXiv identifier (`[arxiv:]YYMM.NNNNN[vN]` or legacy
//! `archive/YYMMNNN[vN]`, plus `arxiv.org/abs/` or `/pdf/` URLs).
bool NormalizeArxiv(std::string_view input, std::string &out);

//! Normalizes an ISSN (ISO 3297 MOD 11) to canonical `XXXX-XXXX` uppercase.
bool NormalizeIssn(std::string_view input, std::string &out);

//! Returns true if input is a valid ISO 3297 ISSN.
bool IsValidIssn(std::string_view input);

//! Normalizes an OpenAlex entity ID (`W...`, `A...`, `S...`, `I...`, `C...`,
//! `P...`, `F...`, `T...`, `G...`, optional `https://openalex.org/` prefix).
bool NormalizeOpenAlexId(std::string_view input, std::string &out);

//! Returns true if input is a syntactically valid OpenAlex ID.
bool IsValidOpenAlexId(std::string_view input);

//! Reconstructs plain-text abstract from an OpenAlex `abstract_inverted_index`
//! JSON object string (`{"token": [pos, ...], ...}`). Returns empty string if
//! input is null/empty object. Throws JsonError on malformed JSON.
std::string ReconstructOpenAlexAbstract(std::string_view inv_idx_json);

struct CrossrefWorkRow {
	std::string doi;
	std::string title;
	std::string work_type;
	std::string container_title;
	std::string issn;
	int64_t published_year = 0;
	bool has_published_year = false;
	std::string publisher;
	int64_t author_count = 0;
	int64_t reference_count = 0;
	int64_t is_referenced_by_count = 0;
	std::string orcids;
	std::string ror_ids;
	std::string license_url;
};

struct CrossrefAuthorRow {
	std::string doi;
	int64_t seq = 0;
	std::string given;
	std::string family;
	std::string orcid;
	std::string affiliation;
	std::string ror_id;
};

struct ParsedCrossrefWork {
	CrossrefWorkRow work;
	std::vector<CrossrefAuthorRow> authors;
};

//! Parses a Crossref work JSON object (raw Public Data File line or REST API
//! `{"message": {...}}` envelope). Throws JsonError on malformed JSON.
void ParseCrossrefWorkJson(std::string_view json, ParsedCrossrefWork &out);

struct DataciteRecordRow {
	std::string doi;
	std::string title;
	std::string resource_type;
	int64_t publication_year = 0;
	bool has_publication_year = false;
	std::string publisher;
	std::string state;
	int64_t creator_count = 0;
	std::string orcids;
	std::string ror_ids;
	std::string related_dois;
	std::string url;
};

struct DataciteCreatorRow {
	std::string doi;
	int64_t seq = 0;
	std::string name;
	std::string name_type;
	std::string given;
	std::string family;
	std::string orcid;
	std::string affiliation;
	std::string ror_id;
};

struct ParsedDataciteRecord {
	DataciteRecordRow record;
	std::vector<DataciteCreatorRow> creators;
};

//! Parses a DataCite CC0 Public Data File JSONL record (`{"id":...,
//! "attributes":{...}}`), REST API `{"data": {...}}` envelope, or bare
//! attributes object. Throws JsonError on malformed JSON.
void ParseDataciteRecordJson(std::string_view json, ParsedDataciteRecord &out);

struct S2agPaperRow {
	int64_t corpus_id = 0;
	bool has_corpus_id = false;
	std::string paper_id;
	std::string doi;
	std::string pmid;
	std::string arxiv_id;
	std::string title;
	std::string venue;
	int64_t year = 0;
	bool has_year = false;
	int64_t citation_count = 0;
	int64_t reference_count = 0;
	int64_t influential_citation_count = 0;
	bool is_open_access = false;
	int64_t author_count = 0;
};

//! Parses a Semantic Scholar Academic Graph (S2AG) `papers` JSONL line or Graph
//! API paper object. Throws JsonError on malformed JSON.
void ParseS2agPaperJson(std::string_view json, S2agPaperRow &out);

struct OpenAlexWorkRow {
	std::string openalex_id;
	std::string doi;
	std::string title;
	std::string work_type;
	int64_t publication_year = 0;
	bool has_publication_year = false;
	int64_t cited_by_count = 0;
	bool is_oa = false;
	std::string primary_source;
	std::string issn;
	std::string orcids;
	std::string ror_ids;
	std::string abstract_text;
};

//! Parses an OpenAlex work JSON object (JSONL snapshot line or REST API work
//! object). Throws JsonError on malformed JSON.
void ParseOpenAlexWorkJson(std::string_view json, OpenAlexWorkRow &out);

struct OpenCitationsEdgeRow {
	std::string oci;
	std::string citing;
	std::string cited;
	std::string citing_doi;
	std::string cited_doi;
	std::string creation;
	std::string timespan;
	bool journal_sc = false;
	bool author_sc = false;
};

//! Parses one OpenCitations Index CSV line (`oci,citing,cited,creation,timespan,
//! journal_sc,author_sc`). Returns false for blank lines, comments, header rows,
//! or lines with fewer than 3 columns.
bool ParseOpenCitationsCsvLine(std::string_view line, OpenCitationsEdgeRow &out);

} // namespace viaf
