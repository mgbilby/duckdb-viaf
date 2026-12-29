#define DUCKDB_EXTENSION_MAIN

//! DuckDB binding layer over the dependency-free VIAF core in src/core/:
//!
//! Scalars:
//!   viaf_valid(id)        -> BOOLEAN
//!   viaf_normalize(id)    -> VARCHAR (bare decimal cluster id, or NULL)
//!   viaf_uri(id)          -> VARCHAR (https://viaf.org/viaf/<id>, or NULL)
//!   viaf_match_key(name)  -> VARCHAR (NACO-inspired dedup/join key)
//!
//! Streaming file readers (local paths, .gz/.zst auto-detect, globs, httpfs URLs;
//! optional `max_records := N`, projection pushdown):
//!   viaf_clusters(path)
//!   viaf_headings(path)
//!   viaf_sources(path)
//!   viaf_works(path)
//!   viaf_redirects(path)
//!   viaf_links(path)
//!
//! Lateral XML twins (for XML strings held in a table column):
//!   viaf_clusters_xml(xml)
//!   viaf_headings_xml(xml)
//!   viaf_sources_xml(xml)
//!   viaf_works_xml(xml)
//!   viaf_redirects_xml(xml)
//!
//! Pure offline crosswalk: makes zero requests to OCLC or VIAF.
//! All DuckDB v1.5.x vs v2.0 differences live in viaf/compat.hpp.

#include "viaf_extension.hpp"

#include "viaf/cluster.hpp"
#include "viaf/compat.hpp"
#include "viaf/id.hpp"
#include "viaf/isni.hpp"
#include "viaf/json.hpp"
#include "viaf/ror.hpp"
#include "viaf/scholarly.hpp"
#include "viaf/xml.hpp"

#include "duckdb.hpp"
#include "duckdb/common/exception.hpp"
#include "duckdb/common/file_system.hpp"
#include "duckdb/main/extension/extension_loader.hpp"

#include <deque>
#include <string>
#include <utility>
#include <vector>

namespace duckdb {

static constexpr size_t READ_BUF_BYTES = 64 * 1024;
static constexpr size_t MAX_RECORD_BYTES = 64 * 1024 * 1024;

// ---------------------------------------------------------------------------
// Scalars
// ---------------------------------------------------------------------------

static void ViafValidFun(DataChunk &args, ExpressionState &, Vector &result) {
	UnaryExecutor::Execute<string_t, bool>(args.data[0], result, args.size(),
	                                       [](string_t id) { return viaf::IsValidId(id.GetString()); });
}

static void ViafNormalizeFun(DataChunk &args, ExpressionState &, Vector &result) {
	ViafUnaryWithNulls<string_t, string_t>(args.data[0], result, args.size(), [&](string_t id, bool &is_null) {
		std::string canonical;
		if (!viaf::NormalizeId(id.GetString(), canonical)) {
			is_null = true;
			return string_t();
		}
		return StringVector::AddString(result, canonical);
	});
}

static void ViafUriFun(DataChunk &args, ExpressionState &, Vector &result) {
	ViafUnaryWithNulls<string_t, string_t>(args.data[0], result, args.size(), [&](string_t id, bool &is_null) {
		std::string uri;
		if (!viaf::ToUri(id.GetString(), uri)) {
			is_null = true;
			return string_t();
		}
		return StringVector::AddString(result, uri);
	});
}

static void ViafMatchKeyFun(DataChunk &args, ExpressionState &, Vector &result) {
	UnaryExecutor::Execute<string_t, string_t>(args.data[0], result, args.size(), [&](string_t name) {
		return StringVector::AddString(result, viaf::MatchKey(name.GetString()));
	});
}

static void IsniValidFun(DataChunk &args, ExpressionState &, Vector &result) {
	UnaryExecutor::Execute<string_t, bool>(args.data[0], result, args.size(),
	                                       [](string_t id) { return viaf::IsValidIsni(id.GetString()); });
}

static void IsniNormalizeFun(DataChunk &args, ExpressionState &, Vector &result) {
	ViafUnaryWithNulls<string_t, string_t>(args.data[0], result, args.size(), [&](string_t id, bool &is_null) {
		std::string canonical;
		if (!viaf::NormalizeIsni(id.GetString(), canonical)) {
			is_null = true;
			return string_t();
		}
		return StringVector::AddString(result, canonical);
	});
}

static void IsniUriFun(DataChunk &args, ExpressionState &, Vector &result) {
	ViafUnaryWithNulls<string_t, string_t>(args.data[0], result, args.size(), [&](string_t id, bool &is_null) {
		std::string uri;
		if (!viaf::CanonicalIsniUri(id.GetString(), uri)) {
			is_null = true;
			return string_t();
		}
		return StringVector::AddString(result, uri);
	});
}

static void DoiValidFun(DataChunk &args, ExpressionState &, Vector &result) {
	UnaryExecutor::Execute<string_t, bool>(args.data[0], result, args.size(),
	                                       [](string_t id) { return viaf::IsValidDoi(id.GetString()); });
}

static void DoiNormalizeFun(DataChunk &args, ExpressionState &, Vector &result) {
	ViafUnaryWithNulls<string_t, string_t>(args.data[0], result, args.size(), [&](string_t id, bool &is_null) {
		std::string canonical;
		if (!viaf::NormalizeDoi(id.GetString(), canonical)) {
			is_null = true;
			return string_t();
		}
		return StringVector::AddString(result, canonical);
	});
}

static void DoiUriFun(DataChunk &args, ExpressionState &, Vector &result) {
	ViafUnaryWithNulls<string_t, string_t>(args.data[0], result, args.size(), [&](string_t id, bool &is_null) {
		std::string uri;
		if (!viaf::CanonicalDoiUri(id.GetString(), uri)) {
			is_null = true;
			return string_t();
		}
		return StringVector::AddString(result, uri);
	});
}

static void OciValidFun(DataChunk &args, ExpressionState &, Vector &result) {
	UnaryExecutor::Execute<string_t, bool>(args.data[0], result, args.size(),
	                                       [](string_t id) { return viaf::IsValidOci(id.GetString()); });
}

static void OmidValidFun(DataChunk &args, ExpressionState &, Vector &result) {
	UnaryExecutor::Execute<string_t, bool>(args.data[0], result, args.size(),
	                                       [](string_t id) { return viaf::IsValidOmid(id.GetString()); });
}

static void PmidValidFun(DataChunk &args, ExpressionState &, Vector &result) {
	UnaryExecutor::Execute<string_t, bool>(args.data[0], result, args.size(),
	                                       [](string_t id) { return viaf::IsValidPmid(id.GetString()); });
}

static void PmidNormalizeFun(DataChunk &args, ExpressionState &, Vector &result) {
	ViafUnaryWithNulls<string_t, string_t>(args.data[0], result, args.size(), [&](string_t id, bool &is_null) {
		std::string canonical;
		if (!viaf::NormalizePmid(id.GetString(), canonical)) {
			is_null = true;
			return string_t();
		}
		return StringVector::AddString(result, canonical);
	});
}

static void ArxivNormalizeFun(DataChunk &args, ExpressionState &, Vector &result) {
	ViafUnaryWithNulls<string_t, string_t>(args.data[0], result, args.size(), [&](string_t id, bool &is_null) {
		std::string canonical;
		if (!viaf::NormalizeArxiv(id.GetString(), canonical)) {
			is_null = true;
			return string_t();
		}
		return StringVector::AddString(result, canonical);
	});
}

static void IssnValidFun(DataChunk &args, ExpressionState &, Vector &result) {
	UnaryExecutor::Execute<string_t, bool>(args.data[0], result, args.size(),
	                                       [](string_t id) { return viaf::IsValidIssn(id.GetString()); });
}

static void IssnNormalizeFun(DataChunk &args, ExpressionState &, Vector &result) {
	ViafUnaryWithNulls<string_t, string_t>(args.data[0], result, args.size(), [&](string_t id, bool &is_null) {
		std::string canonical;
		if (!viaf::NormalizeIssn(id.GetString(), canonical)) {
			is_null = true;
			return string_t();
		}
		return StringVector::AddString(result, canonical);
	});
}

static void OpenAlexValidFun(DataChunk &args, ExpressionState &, Vector &result) {
	UnaryExecutor::Execute<string_t, bool>(args.data[0], result, args.size(),
	                                       [](string_t id) { return viaf::IsValidOpenAlexId(id.GetString()); });
}

static void OpenAlexNormalizeFun(DataChunk &args, ExpressionState &, Vector &result) {
	ViafUnaryWithNulls<string_t, string_t>(args.data[0], result, args.size(), [&](string_t id, bool &is_null) {
		std::string canonical;
		if (!viaf::NormalizeOpenAlexId(id.GetString(), canonical)) {
			is_null = true;
			return string_t();
		}
		return StringVector::AddString(result, canonical);
	});
}

static void OpenAlexAbstractFun(DataChunk &args, ExpressionState &, Vector &result) {
	ViafUnaryWithNulls<string_t, string_t>(args.data[0], result, args.size(), [&](string_t json, bool &is_null) {
		try {
			std::string text = viaf::ReconstructOpenAlexAbstract(json.GetString());
			if (text.empty()) {
				is_null = true;
				return string_t();
			}
			return StringVector::AddString(result, text);
		} catch (const viaf::JsonError &e) {
			throw InvalidInputException("viaf: malformed OpenAlex abstract_inverted_index JSON: %s", string(e.what()));
		}
	});
}

static void RorValidFun(DataChunk &args, ExpressionState &, Vector &result) {
	UnaryExecutor::Execute<string_t, bool>(args.data[0], result, args.size(),
	                                       [](string_t id) { return viaf::IsValidRorId(id.GetString()); });
}

static void RorNormalizeFun(DataChunk &args, ExpressionState &, Vector &result) {
	ViafUnaryWithNulls<string_t, string_t>(args.data[0], result, args.size(), [&](string_t id, bool &is_null) {
		std::string canonical;
		if (!viaf::NormalizeRorId(id.GetString(), canonical)) {
			is_null = true;
			return string_t();
		}
		return StringVector::AddString(result, canonical);
	});
}

static void RorUriFun(DataChunk &args, ExpressionState &, Vector &result) {
	ViafUnaryWithNulls<string_t, string_t>(args.data[0], result, args.size(), [&](string_t id, bool &is_null) {
		std::string uri;
		if (!viaf::CanonicalRorUri(id.GetString(), uri)) {
			is_null = true;
			return string_t();
		}
		return StringVector::AddString(result, uri);
	});
}

// ---------------------------------------------------------------------------
// Table schema descriptors
// ---------------------------------------------------------------------------

enum class ViafTableKind {
	Clusters,
	Headings,
	Sources,
	Works,
	Redirects,
	Links,
	IsniRecords,
	IsniNames,
	IsniSources,
	IsniCreations,
	CrossrefWorks,
	CrossrefAuthors,
	DataciteRecords,
	DataciteCreators,
	S2agPapers,
	OpenAlexWorks,
	OpenCitationsEdges,
	RorOrgs,
	RorNames,
	RorExternalIds,
	RorRelationships,
	RorLocations,
	RorDomains
};

static constexpr bool IsIsniKind(ViafTableKind kind) {
	return kind == ViafTableKind::IsniRecords || kind == ViafTableKind::IsniNames ||
	       kind == ViafTableKind::IsniSources || kind == ViafTableKind::IsniCreations;
}

static constexpr bool IsScholarlyJsonKind(ViafTableKind kind) {
	return kind == ViafTableKind::CrossrefWorks || kind == ViafTableKind::CrossrefAuthors ||
	       kind == ViafTableKind::DataciteRecords || kind == ViafTableKind::DataciteCreators ||
	       kind == ViafTableKind::S2agPapers || kind == ViafTableKind::OpenAlexWorks;
}

static constexpr bool IsRorKind(ViafTableKind kind) {
	return kind == ViafTableKind::RorOrgs || kind == ViafTableKind::RorNames || kind == ViafTableKind::RorExternalIds ||
	       kind == ViafTableKind::RorRelationships || kind == ViafTableKind::RorLocations ||
	       kind == ViafTableKind::RorDomains;
}

static void AddSchema(ViafTableKind kind, vector<LogicalType> &types, ViafBindNames &names) {
	switch (kind) {
	case ViafTableKind::Clusters:
		names.emplace_back("viaf_id");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("name_type");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("birth_date");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("death_date");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("date_type");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("nationalities");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("languages");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("source_count");
		types.push_back(LogicalType::BIGINT);
		names.emplace_back("heading_count");
		types.push_back(LogicalType::BIGINT);
		names.emplace_back("work_count");
		types.push_back(LogicalType::BIGINT);
		names.emplace_back("redirect_to");
		types.push_back(LogicalType::VARCHAR);
		break;
	case ViafTableKind::Headings:
		names.emplace_back("viaf_id");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("heading");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("is_main");
		types.push_back(LogicalType::BOOLEAN);
		names.emplace_back("name_type");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("sources");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("languages");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("scripts");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("match_key");
		types.push_back(LogicalType::VARCHAR);
		break;
	case ViafTableKind::Sources:
		names.emplace_back("viaf_id");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("source_code");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("local_id");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("nsid");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("raw_id");
		types.push_back(LogicalType::VARCHAR);
		break;
	case ViafTableKind::Works:
		names.emplace_back("viaf_id");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("title");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("sources");
		types.push_back(LogicalType::VARCHAR);
		break;
	case ViafTableKind::Redirects:
		names.emplace_back("old_viaf_id");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("new_viaf_id");
		types.push_back(LogicalType::VARCHAR);
		break;
	case ViafTableKind::Links:
		names.emplace_back("viaf_id");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("source_code");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("local_id");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("uri");
		types.push_back(LogicalType::VARCHAR);
		break;
	case ViafTableKind::IsniRecords:
		names.emplace_back("isni");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("entity_type");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("status");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("birth_date");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("death_date");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("nationality");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("name_count");
		types.push_back(LogicalType::BIGINT);
		names.emplace_back("source_count");
		types.push_back(LogicalType::BIGINT);
		names.emplace_back("creation_count");
		types.push_back(LogicalType::BIGINT);
		names.emplace_back("merged_to");
		types.push_back(LogicalType::VARCHAR);
		break;
	case ViafTableKind::IsniNames:
		names.emplace_back("isni");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("name");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("name_type");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("is_preferred");
		types.push_back(LogicalType::BOOLEAN);
		names.emplace_back("script");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("match_key");
		types.push_back(LogicalType::VARCHAR);
		break;
	case ViafTableKind::IsniSources:
		names.emplace_back("isni");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("source_code");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("local_id");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("uri");
		types.push_back(LogicalType::VARCHAR);
		break;
	case ViafTableKind::IsniCreations:
		names.emplace_back("isni");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("title");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("role");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("medium");
		types.push_back(LogicalType::VARCHAR);
		break;
	case ViafTableKind::CrossrefWorks:
		names.emplace_back("doi");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("title");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("work_type");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("container_title");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("issn");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("published_year");
		types.push_back(LogicalType::BIGINT);
		names.emplace_back("publisher");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("author_count");
		types.push_back(LogicalType::BIGINT);
		names.emplace_back("reference_count");
		types.push_back(LogicalType::BIGINT);
		names.emplace_back("is_referenced_by_count");
		types.push_back(LogicalType::BIGINT);
		names.emplace_back("orcids");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("ror_ids");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("license_url");
		types.push_back(LogicalType::VARCHAR);
		break;
	case ViafTableKind::CrossrefAuthors:
		names.emplace_back("doi");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("seq");
		types.push_back(LogicalType::BIGINT);
		names.emplace_back("given");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("family");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("orcid");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("affiliation");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("ror_id");
		types.push_back(LogicalType::VARCHAR);
		break;
	case ViafTableKind::DataciteRecords:
		names.emplace_back("doi");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("title");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("resource_type");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("publication_year");
		types.push_back(LogicalType::BIGINT);
		names.emplace_back("publisher");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("state");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("creator_count");
		types.push_back(LogicalType::BIGINT);
		names.emplace_back("orcids");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("ror_ids");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("related_dois");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("url");
		types.push_back(LogicalType::VARCHAR);
		break;
	case ViafTableKind::DataciteCreators:
		names.emplace_back("doi");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("seq");
		types.push_back(LogicalType::BIGINT);
		names.emplace_back("name");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("name_type");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("given");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("family");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("orcid");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("affiliation");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("ror_id");
		types.push_back(LogicalType::VARCHAR);
		break;
	case ViafTableKind::S2agPapers:
		names.emplace_back("corpus_id");
		types.push_back(LogicalType::BIGINT);
		names.emplace_back("paper_id");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("doi");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("pmid");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("arxiv_id");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("title");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("venue");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("year");
		types.push_back(LogicalType::BIGINT);
		names.emplace_back("citation_count");
		types.push_back(LogicalType::BIGINT);
		names.emplace_back("reference_count");
		types.push_back(LogicalType::BIGINT);
		names.emplace_back("influential_citation_count");
		types.push_back(LogicalType::BIGINT);
		names.emplace_back("is_open_access");
		types.push_back(LogicalType::BOOLEAN);
		names.emplace_back("author_count");
		types.push_back(LogicalType::BIGINT);
		break;
	case ViafTableKind::OpenAlexWorks:
		names.emplace_back("openalex_id");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("doi");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("title");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("work_type");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("publication_year");
		types.push_back(LogicalType::BIGINT);
		names.emplace_back("cited_by_count");
		types.push_back(LogicalType::BIGINT);
		names.emplace_back("is_oa");
		types.push_back(LogicalType::BOOLEAN);
		names.emplace_back("primary_source");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("issn");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("orcids");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("ror_ids");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("abstract");
		types.push_back(LogicalType::VARCHAR);
		break;
	case ViafTableKind::OpenCitationsEdges:
		names.emplace_back("oci");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("citing");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("cited");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("citing_doi");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("cited_doi");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("creation");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("timespan");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("journal_sc");
		types.push_back(LogicalType::BOOLEAN);
		names.emplace_back("author_sc");
		types.push_back(LogicalType::BOOLEAN);
		break;
	case ViafTableKind::RorOrgs:
		names.emplace_back("ror_id");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("display_name");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("status");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("types");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("established");
		types.push_back(LogicalType::BIGINT);
		names.emplace_back("country_code");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("country_name");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("city");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("website");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("wikipedia");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("domains");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("created_date");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("modified_date");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("schema_version");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("name_count");
		types.push_back(LogicalType::BIGINT);
		names.emplace_back("external_id_count");
		types.push_back(LogicalType::BIGINT);
		names.emplace_back("relationship_count");
		types.push_back(LogicalType::BIGINT);
		names.emplace_back("location_count");
		types.push_back(LogicalType::BIGINT);
		break;
	case ViafTableKind::RorNames:
		names.emplace_back("ror_id");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("name");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("types");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("lang");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("is_display");
		types.push_back(LogicalType::BOOLEAN);
		names.emplace_back("match_key");
		types.push_back(LogicalType::VARCHAR);
		break;
	case ViafTableKind::RorExternalIds:
		names.emplace_back("ror_id");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("id_type");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("external_id");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("is_preferred");
		types.push_back(LogicalType::BOOLEAN);
		break;
	case ViafTableKind::RorRelationships:
		names.emplace_back("ror_id");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("rel_type");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("related_ror_id");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("label");
		types.push_back(LogicalType::VARCHAR);
		break;
	case ViafTableKind::RorLocations:
		names.emplace_back("ror_id");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("geonames_id");
		types.push_back(LogicalType::BIGINT);
		names.emplace_back("name");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("subdivision_code");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("subdivision_name");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("country_code");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("country_name");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("continent_code");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("continent_name");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("lat");
		types.push_back(LogicalType::DOUBLE);
		names.emplace_back("lng");
		types.push_back(LogicalType::DOUBLE);
		break;
	case ViafTableKind::RorDomains:
		names.emplace_back("ror_id");
		types.push_back(LogicalType::VARCHAR);
		names.emplace_back("domain");
		types.push_back(LogicalType::VARCHAR);
		break;
	}
}

static void SetVarcharOrNull(Vector &vec, idx_t row, const std::string &val) {
	if (val.empty()) {
		FlatVector::SetNull(vec, row, true);
	} else {
		ViafFlatData<string_t>(vec)[row] = StringVector::AddString(vec, val);
	}
}

static void SetIntOrNull(Vector &vec, idx_t row, int64_t val, bool present) {
	if (!present) {
		FlatVector::SetNull(vec, row, true);
	} else {
		ViafFlatData<int64_t>(vec)[row] = val;
	}
}

static void SetDoubleOrNull(Vector &vec, idx_t row, double val, bool present) {
	if (!present) {
		FlatVector::SetNull(vec, row, true);
	} else {
		ViafFlatData<double>(vec)[row] = val;
	}
}

struct OutputRow {
	ViafTableKind kind = ViafTableKind::Clusters;
	viaf::ClusterRow cluster;
	viaf::HeadingRow heading;
	viaf::SourceRow source;
	viaf::WorkRow work;
	viaf::RedirectRow redirect;
	viaf::LinkRow link;
	viaf::IsniRecordRow isni_rec;
	viaf::IsniNameRow isni_name;
	viaf::IsniSourceRow isni_source;
	viaf::IsniCreationRow isni_creation;
	viaf::CrossrefWorkRow cr_work;
	viaf::CrossrefAuthorRow cr_author;
	viaf::DataciteRecordRow dc_rec;
	viaf::DataciteCreatorRow dc_creator;
	viaf::S2agPaperRow s2ag;
	viaf::OpenAlexWorkRow oa_work;
	viaf::OpenCitationsEdgeRow oc_edge;
	viaf::RorOrgRow ror_org;
	viaf::RorNameRow ror_name;
	viaf::RorExternalIdRow ror_ext_id;
	viaf::RorRelationshipRow ror_rel;
	viaf::RorLocationRow ror_loc;
	viaf::RorDomainRow ror_dom;
};

static void WriteOutputRow(DataChunk &out, idx_t row, const OutputRow &rec, const vector<column_t> *projection) {
	auto emit_col = [&](idx_t out_idx, idx_t col_idx) {
		auto &vec = out.data[out_idx];
		switch (rec.kind) {
		case ViafTableKind::Clusters:
			switch (col_idx) {
			case 0:
				SetVarcharOrNull(vec, row, rec.cluster.viaf_id);
				break;
			case 1:
				SetVarcharOrNull(vec, row, rec.cluster.name_type);
				break;
			case 2:
				SetVarcharOrNull(vec, row, rec.cluster.birth_date);
				break;
			case 3:
				SetVarcharOrNull(vec, row, rec.cluster.death_date);
				break;
			case 4:
				SetVarcharOrNull(vec, row, rec.cluster.date_type);
				break;
			case 5:
				SetVarcharOrNull(vec, row, rec.cluster.nationalities);
				break;
			case 6:
				SetVarcharOrNull(vec, row, rec.cluster.languages);
				break;
			case 7:
				ViafFlatData<int64_t>(vec)[row] = rec.cluster.source_count;
				break;
			case 8:
				ViafFlatData<int64_t>(vec)[row] = rec.cluster.heading_count;
				break;
			case 9:
				ViafFlatData<int64_t>(vec)[row] = rec.cluster.work_count;
				break;
			case 10:
				SetVarcharOrNull(vec, row, rec.cluster.redirect_to);
				break;
			default:
				FlatVector::SetNull(vec, row, true);
				break;
			}
			break;
		case ViafTableKind::Headings:
			switch (col_idx) {
			case 0:
				SetVarcharOrNull(vec, row, rec.heading.viaf_id);
				break;
			case 1:
				SetVarcharOrNull(vec, row, rec.heading.heading);
				break;
			case 2:
				ViafFlatData<bool>(vec)[row] = rec.heading.is_main;
				break;
			case 3:
				SetVarcharOrNull(vec, row, rec.heading.name_type);
				break;
			case 4:
				SetVarcharOrNull(vec, row, rec.heading.sources);
				break;
			case 5:
				SetVarcharOrNull(vec, row, rec.heading.languages);
				break;
			case 6:
				SetVarcharOrNull(vec, row, rec.heading.scripts);
				break;
			case 7:
				SetVarcharOrNull(vec, row, rec.heading.match_key);
				break;
			default:
				FlatVector::SetNull(vec, row, true);
				break;
			}
			break;
		case ViafTableKind::Sources:
			switch (col_idx) {
			case 0:
				SetVarcharOrNull(vec, row, rec.source.viaf_id);
				break;
			case 1:
				SetVarcharOrNull(vec, row, rec.source.source_code);
				break;
			case 2:
				SetVarcharOrNull(vec, row, rec.source.local_id);
				break;
			case 3:
				SetVarcharOrNull(vec, row, rec.source.nsid);
				break;
			case 4:
				SetVarcharOrNull(vec, row, rec.source.raw_id);
				break;
			default:
				FlatVector::SetNull(vec, row, true);
				break;
			}
			break;
		case ViafTableKind::Works:
			switch (col_idx) {
			case 0:
				SetVarcharOrNull(vec, row, rec.work.viaf_id);
				break;
			case 1:
				SetVarcharOrNull(vec, row, rec.work.title);
				break;
			case 2:
				SetVarcharOrNull(vec, row, rec.work.sources);
				break;
			default:
				FlatVector::SetNull(vec, row, true);
				break;
			}
			break;
		case ViafTableKind::Redirects:
			switch (col_idx) {
			case 0:
				SetVarcharOrNull(vec, row, rec.redirect.old_viaf_id);
				break;
			case 1:
				SetVarcharOrNull(vec, row, rec.redirect.new_viaf_id);
				break;
			default:
				FlatVector::SetNull(vec, row, true);
				break;
			}
			break;
		case ViafTableKind::Links:
			switch (col_idx) {
			case 0:
				SetVarcharOrNull(vec, row, rec.link.viaf_id);
				break;
			case 1:
				SetVarcharOrNull(vec, row, rec.link.source_code);
				break;
			case 2:
				SetVarcharOrNull(vec, row, rec.link.local_id);
				break;
			case 3:
				SetVarcharOrNull(vec, row, rec.link.uri);
				break;
			default:
				FlatVector::SetNull(vec, row, true);
				break;
			}
			break;
		case ViafTableKind::IsniRecords:
			switch (col_idx) {
			case 0:
				SetVarcharOrNull(vec, row, rec.isni_rec.isni);
				break;
			case 1:
				SetVarcharOrNull(vec, row, rec.isni_rec.entity_type);
				break;
			case 2:
				SetVarcharOrNull(vec, row, rec.isni_rec.status);
				break;
			case 3:
				SetVarcharOrNull(vec, row, rec.isni_rec.birth_date);
				break;
			case 4:
				SetVarcharOrNull(vec, row, rec.isni_rec.death_date);
				break;
			case 5:
				SetVarcharOrNull(vec, row, rec.isni_rec.nationality);
				break;
			case 6:
				ViafFlatData<int64_t>(vec)[row] = rec.isni_rec.name_count;
				break;
			case 7:
				ViafFlatData<int64_t>(vec)[row] = rec.isni_rec.source_count;
				break;
			case 8:
				ViafFlatData<int64_t>(vec)[row] = rec.isni_rec.creation_count;
				break;
			case 9:
				SetVarcharOrNull(vec, row, rec.isni_rec.merged_to);
				break;
			default:
				FlatVector::SetNull(vec, row, true);
				break;
			}
			break;
		case ViafTableKind::IsniNames:
			switch (col_idx) {
			case 0:
				SetVarcharOrNull(vec, row, rec.isni_name.isni);
				break;
			case 1:
				SetVarcharOrNull(vec, row, rec.isni_name.name);
				break;
			case 2:
				SetVarcharOrNull(vec, row, rec.isni_name.name_type);
				break;
			case 3:
				ViafFlatData<bool>(vec)[row] = rec.isni_name.is_preferred;
				break;
			case 4:
				SetVarcharOrNull(vec, row, rec.isni_name.script);
				break;
			case 5:
				SetVarcharOrNull(vec, row, rec.isni_name.match_key);
				break;
			default:
				FlatVector::SetNull(vec, row, true);
				break;
			}
			break;
		case ViafTableKind::IsniSources:
			switch (col_idx) {
			case 0:
				SetVarcharOrNull(vec, row, rec.isni_source.isni);
				break;
			case 1:
				SetVarcharOrNull(vec, row, rec.isni_source.source_code);
				break;
			case 2:
				SetVarcharOrNull(vec, row, rec.isni_source.local_id);
				break;
			case 3:
				SetVarcharOrNull(vec, row, rec.isni_source.uri);
				break;
			default:
				FlatVector::SetNull(vec, row, true);
				break;
			}
			break;
		case ViafTableKind::IsniCreations:
			switch (col_idx) {
			case 0:
				SetVarcharOrNull(vec, row, rec.isni_creation.isni);
				break;
			case 1:
				SetVarcharOrNull(vec, row, rec.isni_creation.title);
				break;
			case 2:
				SetVarcharOrNull(vec, row, rec.isni_creation.role);
				break;
			case 3:
				SetVarcharOrNull(vec, row, rec.isni_creation.medium);
				break;
			default:
				FlatVector::SetNull(vec, row, true);
				break;
			}
			break;
		case ViafTableKind::CrossrefWorks:
			switch (col_idx) {
			case 0:
				SetVarcharOrNull(vec, row, rec.cr_work.doi);
				break;
			case 1:
				SetVarcharOrNull(vec, row, rec.cr_work.title);
				break;
			case 2:
				SetVarcharOrNull(vec, row, rec.cr_work.work_type);
				break;
			case 3:
				SetVarcharOrNull(vec, row, rec.cr_work.container_title);
				break;
			case 4:
				SetVarcharOrNull(vec, row, rec.cr_work.issn);
				break;
			case 5:
				SetIntOrNull(vec, row, rec.cr_work.published_year, rec.cr_work.has_published_year);
				break;
			case 6:
				SetVarcharOrNull(vec, row, rec.cr_work.publisher);
				break;
			case 7:
				ViafFlatData<int64_t>(vec)[row] = rec.cr_work.author_count;
				break;
			case 8:
				ViafFlatData<int64_t>(vec)[row] = rec.cr_work.reference_count;
				break;
			case 9:
				ViafFlatData<int64_t>(vec)[row] = rec.cr_work.is_referenced_by_count;
				break;
			case 10:
				SetVarcharOrNull(vec, row, rec.cr_work.orcids);
				break;
			case 11:
				SetVarcharOrNull(vec, row, rec.cr_work.ror_ids);
				break;
			case 12:
				SetVarcharOrNull(vec, row, rec.cr_work.license_url);
				break;
			default:
				FlatVector::SetNull(vec, row, true);
				break;
			}
			break;
		case ViafTableKind::CrossrefAuthors:
			switch (col_idx) {
			case 0:
				SetVarcharOrNull(vec, row, rec.cr_author.doi);
				break;
			case 1:
				ViafFlatData<int64_t>(vec)[row] = rec.cr_author.seq;
				break;
			case 2:
				SetVarcharOrNull(vec, row, rec.cr_author.given);
				break;
			case 3:
				SetVarcharOrNull(vec, row, rec.cr_author.family);
				break;
			case 4:
				SetVarcharOrNull(vec, row, rec.cr_author.orcid);
				break;
			case 5:
				SetVarcharOrNull(vec, row, rec.cr_author.affiliation);
				break;
			case 6:
				SetVarcharOrNull(vec, row, rec.cr_author.ror_id);
				break;
			default:
				FlatVector::SetNull(vec, row, true);
				break;
			}
			break;
		case ViafTableKind::DataciteRecords:
			switch (col_idx) {
			case 0:
				SetVarcharOrNull(vec, row, rec.dc_rec.doi);
				break;
			case 1:
				SetVarcharOrNull(vec, row, rec.dc_rec.title);
				break;
			case 2:
				SetVarcharOrNull(vec, row, rec.dc_rec.resource_type);
				break;
			case 3:
				SetIntOrNull(vec, row, rec.dc_rec.publication_year, rec.dc_rec.has_publication_year);
				break;
			case 4:
				SetVarcharOrNull(vec, row, rec.dc_rec.publisher);
				break;
			case 5:
				SetVarcharOrNull(vec, row, rec.dc_rec.state);
				break;
			case 6:
				ViafFlatData<int64_t>(vec)[row] = rec.dc_rec.creator_count;
				break;
			case 7:
				SetVarcharOrNull(vec, row, rec.dc_rec.orcids);
				break;
			case 8:
				SetVarcharOrNull(vec, row, rec.dc_rec.ror_ids);
				break;
			case 9:
				SetVarcharOrNull(vec, row, rec.dc_rec.related_dois);
				break;
			case 10:
				SetVarcharOrNull(vec, row, rec.dc_rec.url);
				break;
			default:
				FlatVector::SetNull(vec, row, true);
				break;
			}
			break;
		case ViafTableKind::DataciteCreators:
			switch (col_idx) {
			case 0:
				SetVarcharOrNull(vec, row, rec.dc_creator.doi);
				break;
			case 1:
				ViafFlatData<int64_t>(vec)[row] = rec.dc_creator.seq;
				break;
			case 2:
				SetVarcharOrNull(vec, row, rec.dc_creator.name);
				break;
			case 3:
				SetVarcharOrNull(vec, row, rec.dc_creator.name_type);
				break;
			case 4:
				SetVarcharOrNull(vec, row, rec.dc_creator.given);
				break;
			case 5:
				SetVarcharOrNull(vec, row, rec.dc_creator.family);
				break;
			case 6:
				SetVarcharOrNull(vec, row, rec.dc_creator.orcid);
				break;
			case 7:
				SetVarcharOrNull(vec, row, rec.dc_creator.affiliation);
				break;
			case 8:
				SetVarcharOrNull(vec, row, rec.dc_creator.ror_id);
				break;
			default:
				FlatVector::SetNull(vec, row, true);
				break;
			}
			break;
		case ViafTableKind::S2agPapers:
			switch (col_idx) {
			case 0:
				SetIntOrNull(vec, row, rec.s2ag.corpus_id, rec.s2ag.has_corpus_id);
				break;
			case 1:
				SetVarcharOrNull(vec, row, rec.s2ag.paper_id);
				break;
			case 2:
				SetVarcharOrNull(vec, row, rec.s2ag.doi);
				break;
			case 3:
				SetVarcharOrNull(vec, row, rec.s2ag.pmid);
				break;
			case 4:
				SetVarcharOrNull(vec, row, rec.s2ag.arxiv_id);
				break;
			case 5:
				SetVarcharOrNull(vec, row, rec.s2ag.title);
				break;
			case 6:
				SetVarcharOrNull(vec, row, rec.s2ag.venue);
				break;
			case 7:
				SetIntOrNull(vec, row, rec.s2ag.year, rec.s2ag.has_year);
				break;
			case 8:
				ViafFlatData<int64_t>(vec)[row] = rec.s2ag.citation_count;
				break;
			case 9:
				ViafFlatData<int64_t>(vec)[row] = rec.s2ag.reference_count;
				break;
			case 10:
				ViafFlatData<int64_t>(vec)[row] = rec.s2ag.influential_citation_count;
				break;
			case 11:
				ViafFlatData<bool>(vec)[row] = rec.s2ag.is_open_access;
				break;
			case 12:
				ViafFlatData<int64_t>(vec)[row] = rec.s2ag.author_count;
				break;
			default:
				FlatVector::SetNull(vec, row, true);
				break;
			}
			break;
		case ViafTableKind::OpenAlexWorks:
			switch (col_idx) {
			case 0:
				SetVarcharOrNull(vec, row, rec.oa_work.openalex_id);
				break;
			case 1:
				SetVarcharOrNull(vec, row, rec.oa_work.doi);
				break;
			case 2:
				SetVarcharOrNull(vec, row, rec.oa_work.title);
				break;
			case 3:
				SetVarcharOrNull(vec, row, rec.oa_work.work_type);
				break;
			case 4:
				SetIntOrNull(vec, row, rec.oa_work.publication_year, rec.oa_work.has_publication_year);
				break;
			case 5:
				ViafFlatData<int64_t>(vec)[row] = rec.oa_work.cited_by_count;
				break;
			case 6:
				ViafFlatData<bool>(vec)[row] = rec.oa_work.is_oa;
				break;
			case 7:
				SetVarcharOrNull(vec, row, rec.oa_work.primary_source);
				break;
			case 8:
				SetVarcharOrNull(vec, row, rec.oa_work.issn);
				break;
			case 9:
				SetVarcharOrNull(vec, row, rec.oa_work.orcids);
				break;
			case 10:
				SetVarcharOrNull(vec, row, rec.oa_work.ror_ids);
				break;
			case 11:
				SetVarcharOrNull(vec, row, rec.oa_work.abstract_text);
				break;
			default:
				FlatVector::SetNull(vec, row, true);
				break;
			}
			break;
		case ViafTableKind::OpenCitationsEdges:
			switch (col_idx) {
			case 0:
				SetVarcharOrNull(vec, row, rec.oc_edge.oci);
				break;
			case 1:
				SetVarcharOrNull(vec, row, rec.oc_edge.citing);
				break;
			case 2:
				SetVarcharOrNull(vec, row, rec.oc_edge.cited);
				break;
			case 3:
				SetVarcharOrNull(vec, row, rec.oc_edge.citing_doi);
				break;
			case 4:
				SetVarcharOrNull(vec, row, rec.oc_edge.cited_doi);
				break;
			case 5:
				SetVarcharOrNull(vec, row, rec.oc_edge.creation);
				break;
			case 6:
				SetVarcharOrNull(vec, row, rec.oc_edge.timespan);
				break;
			case 7:
				ViafFlatData<bool>(vec)[row] = rec.oc_edge.journal_sc;
				break;
			case 8:
				ViafFlatData<bool>(vec)[row] = rec.oc_edge.author_sc;
				break;
			default:
				FlatVector::SetNull(vec, row, true);
				break;
			}
			break;
		case ViafTableKind::RorOrgs:
			switch (col_idx) {
			case 0:
				SetVarcharOrNull(vec, row, rec.ror_org.ror_id);
				break;
			case 1:
				SetVarcharOrNull(vec, row, rec.ror_org.display_name);
				break;
			case 2:
				SetVarcharOrNull(vec, row, rec.ror_org.status);
				break;
			case 3:
				SetVarcharOrNull(vec, row, rec.ror_org.types);
				break;
			case 4:
				SetIntOrNull(vec, row, rec.ror_org.established, rec.ror_org.has_established);
				break;
			case 5:
				SetVarcharOrNull(vec, row, rec.ror_org.country_code);
				break;
			case 6:
				SetVarcharOrNull(vec, row, rec.ror_org.country_name);
				break;
			case 7:
				SetVarcharOrNull(vec, row, rec.ror_org.city);
				break;
			case 8:
				SetVarcharOrNull(vec, row, rec.ror_org.website);
				break;
			case 9:
				SetVarcharOrNull(vec, row, rec.ror_org.wikipedia);
				break;
			case 10:
				SetVarcharOrNull(vec, row, rec.ror_org.domains);
				break;
			case 11:
				SetVarcharOrNull(vec, row, rec.ror_org.created_date);
				break;
			case 12:
				SetVarcharOrNull(vec, row, rec.ror_org.modified_date);
				break;
			case 13:
				SetVarcharOrNull(vec, row, rec.ror_org.schema_version);
				break;
			case 14:
				ViafFlatData<int64_t>(vec)[row] = rec.ror_org.name_count;
				break;
			case 15:
				ViafFlatData<int64_t>(vec)[row] = rec.ror_org.external_id_count;
				break;
			case 16:
				ViafFlatData<int64_t>(vec)[row] = rec.ror_org.relationship_count;
				break;
			case 17:
				ViafFlatData<int64_t>(vec)[row] = rec.ror_org.location_count;
				break;
			default:
				FlatVector::SetNull(vec, row, true);
				break;
			}
			break;
		case ViafTableKind::RorNames:
			switch (col_idx) {
			case 0:
				SetVarcharOrNull(vec, row, rec.ror_name.ror_id);
				break;
			case 1:
				SetVarcharOrNull(vec, row, rec.ror_name.name);
				break;
			case 2:
				SetVarcharOrNull(vec, row, rec.ror_name.types);
				break;
			case 3:
				SetVarcharOrNull(vec, row, rec.ror_name.lang);
				break;
			case 4:
				ViafFlatData<bool>(vec)[row] = rec.ror_name.is_display;
				break;
			case 5:
				SetVarcharOrNull(vec, row, rec.ror_name.match_key);
				break;
			default:
				FlatVector::SetNull(vec, row, true);
				break;
			}
			break;
		case ViafTableKind::RorExternalIds:
			switch (col_idx) {
			case 0:
				SetVarcharOrNull(vec, row, rec.ror_ext_id.ror_id);
				break;
			case 1:
				SetVarcharOrNull(vec, row, rec.ror_ext_id.id_type);
				break;
			case 2:
				SetVarcharOrNull(vec, row, rec.ror_ext_id.external_id);
				break;
			case 3:
				ViafFlatData<bool>(vec)[row] = rec.ror_ext_id.is_preferred;
				break;
			default:
				FlatVector::SetNull(vec, row, true);
				break;
			}
			break;
		case ViafTableKind::RorRelationships:
			switch (col_idx) {
			case 0:
				SetVarcharOrNull(vec, row, rec.ror_rel.ror_id);
				break;
			case 1:
				SetVarcharOrNull(vec, row, rec.ror_rel.rel_type);
				break;
			case 2:
				SetVarcharOrNull(vec, row, rec.ror_rel.related_ror_id);
				break;
			case 3:
				SetVarcharOrNull(vec, row, rec.ror_rel.label);
				break;
			default:
				FlatVector::SetNull(vec, row, true);
				break;
			}
			break;
		case ViafTableKind::RorLocations:
			switch (col_idx) {
			case 0:
				SetVarcharOrNull(vec, row, rec.ror_loc.ror_id);
				break;
			case 1:
				SetIntOrNull(vec, row, rec.ror_loc.geonames_id, rec.ror_loc.has_geonames_id);
				break;
			case 2:
				SetVarcharOrNull(vec, row, rec.ror_loc.name);
				break;
			case 3:
				SetVarcharOrNull(vec, row, rec.ror_loc.subdivision_code);
				break;
			case 4:
				SetVarcharOrNull(vec, row, rec.ror_loc.subdivision_name);
				break;
			case 5:
				SetVarcharOrNull(vec, row, rec.ror_loc.country_code);
				break;
			case 6:
				SetVarcharOrNull(vec, row, rec.ror_loc.country_name);
				break;
			case 7:
				SetVarcharOrNull(vec, row, rec.ror_loc.continent_code);
				break;
			case 8:
				SetVarcharOrNull(vec, row, rec.ror_loc.continent_name);
				break;
			case 9:
				SetDoubleOrNull(vec, row, rec.ror_loc.lat, rec.ror_loc.has_lat);
				break;
			case 10:
				SetDoubleOrNull(vec, row, rec.ror_loc.lng, rec.ror_loc.has_lng);
				break;
			default:
				FlatVector::SetNull(vec, row, true);
				break;
			}
			break;
		case ViafTableKind::RorDomains:
			switch (col_idx) {
			case 0:
				SetVarcharOrNull(vec, row, rec.ror_dom.ror_id);
				break;
			case 1:
				SetVarcharOrNull(vec, row, rec.ror_dom.domain);
				break;
			default:
				FlatVector::SetNull(vec, row, true);
				break;
			}
			break;
		}
	};

	const idx_t schema_cols = [&]() -> idx_t {
		switch (rec.kind) {
		case ViafTableKind::Clusters:
			return 11;
		case ViafTableKind::Headings:
			return 8;
		case ViafTableKind::Sources:
			return 5;
		case ViafTableKind::Works:
			return 3;
		case ViafTableKind::Redirects:
			return 2;
		case ViafTableKind::Links:
			return 4;
		case ViafTableKind::IsniRecords:
			return 10;
		case ViafTableKind::IsniNames:
			return 6;
		case ViafTableKind::IsniSources:
			return 4;
		case ViafTableKind::IsniCreations:
			return 4;
		case ViafTableKind::CrossrefWorks:
			return 13;
		case ViafTableKind::CrossrefAuthors:
			return 7;
		case ViafTableKind::DataciteRecords:
			return 11;
		case ViafTableKind::DataciteCreators:
			return 9;
		case ViafTableKind::S2agPapers:
			return 13;
		case ViafTableKind::OpenAlexWorks:
			return 12;
		case ViafTableKind::OpenCitationsEdges:
			return 9;
		case ViafTableKind::RorOrgs:
			return 18;
		case ViafTableKind::RorNames:
			return 6;
		case ViafTableKind::RorExternalIds:
			return 4;
		case ViafTableKind::RorRelationships:
			return 4;
		case ViafTableKind::RorLocations:
			return 11;
		case ViafTableKind::RorDomains:
			return 2;
		}
		return 0;
	}();
	const idx_t n = projection ? MinValue<idx_t>(projection->size(), out.ColumnCount())
	                           : MinValue<idx_t>(schema_cols, out.ColumnCount());
	for (idx_t i = 0; i < n; i++) {
		emit_col(i, projection ? (*projection)[i] : i);
	}
}

static void AppendRorOrgRows(ViafTableKind kind, const viaf::ParsedRorOrg &parsed, std::deque<OutputRow> &queue) {
	switch (kind) {
	case ViafTableKind::RorOrgs: {
		OutputRow row;
		row.kind = kind;
		row.ror_org = parsed.org;
		queue.push_back(std::move(row));
		break;
	}
	case ViafTableKind::RorNames:
		for (const auto &n : parsed.names) {
			OutputRow row;
			row.kind = kind;
			row.ror_name = n;
			queue.push_back(std::move(row));
		}
		break;
	case ViafTableKind::RorExternalIds:
		for (const auto &e : parsed.external_ids) {
			OutputRow row;
			row.kind = kind;
			row.ror_ext_id = e;
			queue.push_back(std::move(row));
		}
		break;
	case ViafTableKind::RorRelationships:
		for (const auto &r : parsed.relationships) {
			OutputRow row;
			row.kind = kind;
			row.ror_rel = r;
			queue.push_back(std::move(row));
		}
		break;
	case ViafTableKind::RorLocations:
		for (const auto &l : parsed.locations) {
			OutputRow row;
			row.kind = kind;
			row.ror_loc = l;
			queue.push_back(std::move(row));
		}
		break;
	case ViafTableKind::RorDomains:
		for (const auto &d : parsed.domains) {
			OutputRow row;
			row.kind = kind;
			row.ror_dom = d;
			queue.push_back(std::move(row));
		}
		break;
	default:
		break;
	}
}

static void AppendRorJson(ViafTableKind kind, std::string_view json, std::deque<OutputRow> &queue) {
	std::vector<viaf::ParsedRorOrg> parsed;
	try {
		viaf::ParseRorOrgsJson(json, parsed);
	} catch (const viaf::JsonError &e) {
		throw InvalidInputException("viaf: malformed ROR JSON: %s", string(e.what()));
	}
	for (const auto &org : parsed) {
		AppendRorOrgRows(kind, org, queue);
	}
}

static bool AppendScholarlyJsonLine(ViafTableKind kind, const std::string &line, std::deque<OutputRow> &queue) {
	std::string_view s = line;
	if (s.size() >= 3 && static_cast<unsigned char>(s[0]) == 0xEF && static_cast<unsigned char>(s[1]) == 0xBB &&
	    static_cast<unsigned char>(s[2]) == 0xBF) {
		s.remove_prefix(3);
	}
	while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n')) {
		s.remove_prefix(1);
	}
	if (s.empty()) {
		return false;
	}
	try {
		switch (kind) {
		case ViafTableKind::CrossrefWorks: {
			viaf::ParsedCrossrefWork parsed;
			viaf::ParseCrossrefWorkJson(s, parsed);
			OutputRow row;
			row.kind = kind;
			row.cr_work = std::move(parsed.work);
			queue.push_back(std::move(row));
			return true;
		}
		case ViafTableKind::CrossrefAuthors: {
			viaf::ParsedCrossrefWork parsed;
			viaf::ParseCrossrefWorkJson(s, parsed);
			for (auto &a : parsed.authors) {
				OutputRow row;
				row.kind = kind;
				row.cr_author = std::move(a);
				queue.push_back(std::move(row));
			}
			return true;
		}
		case ViafTableKind::DataciteRecords: {
			viaf::ParsedDataciteRecord parsed;
			viaf::ParseDataciteRecordJson(s, parsed);
			OutputRow row;
			row.kind = kind;
			row.dc_rec = std::move(parsed.record);
			queue.push_back(std::move(row));
			return true;
		}
		case ViafTableKind::DataciteCreators: {
			viaf::ParsedDataciteRecord parsed;
			viaf::ParseDataciteRecordJson(s, parsed);
			for (auto &c : parsed.creators) {
				OutputRow row;
				row.kind = kind;
				row.dc_creator = std::move(c);
				queue.push_back(std::move(row));
			}
			return true;
		}
		case ViafTableKind::S2agPapers: {
			viaf::S2agPaperRow parsed;
			viaf::ParseS2agPaperJson(s, parsed);
			OutputRow row;
			row.kind = kind;
			row.s2ag = std::move(parsed);
			queue.push_back(std::move(row));
			return true;
		}
		case ViafTableKind::OpenAlexWorks: {
			viaf::OpenAlexWorkRow parsed;
			viaf::ParseOpenAlexWorkJson(s, parsed);
			OutputRow row;
			row.kind = kind;
			row.oa_work = std::move(parsed);
			queue.push_back(std::move(row));
			return true;
		}
		default:
			return false;
		}
	} catch (const viaf::JsonError &e) {
		throw InvalidInputException("viaf: malformed scholarly JSON: %s", string(e.what()));
	}
}

static void AppendIsniRows(ViafTableKind kind, const viaf::ParsedIsniRecord &parsed, std::deque<OutputRow> &queue) {
	switch (kind) {
	case ViafTableKind::IsniRecords: {
		OutputRow row;
		row.kind = kind;
		row.isni_rec = parsed.record;
		queue.push_back(std::move(row));
		break;
	}
	case ViafTableKind::IsniNames:
		for (const auto &n : parsed.names) {
			OutputRow row;
			row.kind = kind;
			row.isni_name = n;
			queue.push_back(std::move(row));
		}
		break;
	case ViafTableKind::IsniSources:
		for (const auto &s : parsed.sources) {
			OutputRow row;
			row.kind = kind;
			row.isni_source = s;
			queue.push_back(std::move(row));
		}
		break;
	case ViafTableKind::IsniCreations:
		for (const auto &c : parsed.creations) {
			OutputRow row;
			row.kind = kind;
			row.isni_creation = c;
			queue.push_back(std::move(row));
		}
		break;
	default:
		break;
	}
}

static void AppendClusterRows(ViafTableKind kind, const viaf::ParsedCluster &parsed, std::deque<OutputRow> &queue) {
	switch (kind) {
	case ViafTableKind::Clusters: {
		OutputRow row;
		row.kind = kind;
		row.cluster = parsed.cluster;
		queue.push_back(std::move(row));
		break;
	}
	case ViafTableKind::Headings:
		for (const auto &h : parsed.headings) {
			OutputRow row;
			row.kind = kind;
			row.heading = h;
			queue.push_back(std::move(row));
		}
		break;
	case ViafTableKind::Sources:
		for (const auto &s : parsed.sources) {
			OutputRow row;
			row.kind = kind;
			row.source = s;
			queue.push_back(std::move(row));
		}
		break;
	case ViafTableKind::Works:
		for (const auto &w : parsed.works) {
			OutputRow row;
			row.kind = kind;
			row.work = w;
			queue.push_back(std::move(row));
		}
		break;
	case ViafTableKind::Redirects:
		for (const auto &r : parsed.redirects) {
			OutputRow row;
			row.kind = kind;
			row.redirect = r;
			queue.push_back(std::move(row));
		}
		break;
	case ViafTableKind::Links:
	case ViafTableKind::IsniRecords:
	case ViafTableKind::IsniNames:
	case ViafTableKind::IsniSources:
	case ViafTableKind::IsniCreations:
		break;
	}
}

// ---------------------------------------------------------------------------
// Streaming line reader (constant memory over local or remote httpfs files)
// ---------------------------------------------------------------------------

struct StreamLineReader {
	unique_ptr<FileHandle> handle;
	std::string buf;
	size_t pos = 0;
	bool eof = false;

	bool NextLine(std::string &out) {
		out.clear();
		while (true) {
			const size_t nl = buf.find('\n', pos);
			if (nl != std::string::npos) {
				out.append(buf, pos, nl - pos);
				pos = nl + 1;
				if (!out.empty() && out.back() == '\r') {
					out.pop_back();
				}
				return true;
			}
			if (pos < buf.size()) {
				out.append(buf, pos, buf.size() - pos);
				if (out.size() > MAX_RECORD_BYTES) {
					throw InvalidInputException("viaf: line exceeds maximum record size of %llu bytes",
					                            static_cast<uint64_t>(MAX_RECORD_BYTES));
				}
			}
			buf.clear();
			pos = 0;
			if (eof) {
				if (!out.empty()) {
					if (out.back() == '\r') {
						out.pop_back();
					}
					return true;
				}
				return false;
			}
			char chunk[READ_BUF_BYTES];
			auto n = handle->Read(chunk, sizeof(chunk));
			if (n <= 0) {
				eof = true;
			} else {
				buf.append(chunk, static_cast<size_t>(n));
			}
		}
	}
};

// ---------------------------------------------------------------------------
// File reader bind/init/scan
// ---------------------------------------------------------------------------

template <ViafTableKind KIND>
struct ViafFileBindData : public TableFunctionData {
	vector<string> paths;
	int64_t max_records = -1;
};

struct ViafFileGlobalState : public GlobalTableFunctionState {
	size_t file_idx = 0;
	int64_t records_read = 0;
	bool done = false;
	bool has_open_file = false;
	StreamLineReader reader;
	std::string pending_xml;
	bool in_multiline_xml = false;
	std::deque<OutputRow> pending_rows;
	vector<column_t> projection;

	idx_t MaxThreads() const override {
		return 1;
	}
};

template <ViafTableKind KIND>
static unique_ptr<FunctionData> ViafFileBind(ClientContext &context, TableFunctionBindInput &input,
                                             vector<LogicalType> &return_types, ViafBindNames &names) {
	auto result = make_uniq<ViafFileBindData<KIND>>();
	AddSchema(KIND, return_types, names);

	const string pattern = input.inputs[0].GetValue<string>();
	if (ViafReaderGlobsItself() && FileSystem::HasGlob(pattern)) {
		auto &fs = FileSystem::GetFileSystem(context);
		for (auto &match : fs.Glob(pattern)) {
			result->paths.push_back(match.path);
		}
	} else {
		result->paths.push_back(pattern);
	}

	auto kv = input.named_parameters.find("max_records");
	if (kv != input.named_parameters.end() && !kv->second.IsNull()) {
		int64_t lim = kv->second.GetValue<int64_t>();
		if (lim < 0) {
			throw InvalidInputException("viaf: max_records must be >= 0");
		}
		result->max_records = lim;
	}
	return std::move(result);
}

static unique_ptr<GlobalTableFunctionState> ViafFileInit(ClientContext &, TableFunctionInitInput &input) {
	auto state = make_uniq<ViafFileGlobalState>();
	if (input.CanRemoveFilterColumns()) {
		state->projection = input.column_indexes.empty() ? vector<column_t>() : input.column_ids;
	} else {
		state->projection = input.column_ids;
	}
	return std::move(state);
}

static bool ContainsClusterCloseTag(std::string_view s) {
	return s.find("VIAFCluster>") != std::string_view::npos &&
	       (s.find("</") != std::string_view::npos || s.find("/>") != std::string_view::npos);
}

template <ViafTableKind KIND>
static void ViafFileScan(ClientContext &context, TableFunctionInput &data_p, DataChunk &output) {
	auto &bind = data_p.bind_data->Cast<ViafFileBindData<KIND>>();
	auto &state = data_p.global_state->Cast<ViafFileGlobalState>();

	auto &fs = FileSystem::GetFileSystem(context);
	std::string line;
	idx_t out_count = 0;

	while (out_count < STANDARD_VECTOR_SIZE) {
		if (!state.pending_rows.empty()) {
			WriteOutputRow(output, out_count++, state.pending_rows.front(),
			               state.projection.empty() ? nullptr : &state.projection);
			state.pending_rows.pop_front();
			continue;
		}
		if (state.done) {
			break;
		}
		if (bind.max_records >= 0 && state.records_read >= bind.max_records) {
			state.done = true;
			break;
		}
		if (!state.has_open_file) {
			if (state.file_idx >= bind.paths.size()) {
				state.done = true;
				break;
			}
			const auto &path = bind.paths[state.file_idx++];
			state.reader = StreamLineReader {};
			state.reader.handle = fs.OpenFile(path, FileFlags::FILE_FLAGS_READ | FileCompressionType::AUTO_DETECT);
			state.has_open_file = true;
			state.pending_xml.clear();
			state.in_multiline_xml = false;
		}
		if (!state.reader.NextLine(line)) {
			state.has_open_file = false;
			if (!state.pending_xml.empty()) {
				if constexpr (IsIsniKind(KIND)) {
					std::vector<viaf::ParsedIsniRecord> parsed;
					try {
						viaf::ParseIsniRecordsXml(state.pending_xml.data(), state.pending_xml.size(), parsed);
					} catch (const viaf::XmlError &e) {
						throw InvalidInputException("viaf: malformed ISNI XML: %s", string(e.what()));
					}
					for (const auto &r : parsed) {
						AppendIsniRows(KIND, r, state.pending_rows);
					}
				} else {
					std::vector<viaf::ParsedCluster> parsed;
					try {
						viaf::ParseClustersXml(state.pending_xml.data(), state.pending_xml.size(), parsed);
					} catch (const viaf::XmlError &e) {
						throw InvalidInputException("viaf: malformed cluster XML: %s", string(e.what()));
					}
					for (const auto &c : parsed) {
						AppendClusterRows(KIND, c, state.pending_rows);
					}
				}
				state.pending_xml.clear();
				state.in_multiline_xml = false;
			}
			continue;
		}

		if constexpr (KIND == ViafTableKind::Links) {
			viaf::LinkRow link;
			if (viaf::ParseLinkLine(line, link)) {
				OutputRow row;
				row.kind = KIND;
				row.link = std::move(link);
				state.pending_rows.push_back(std::move(row));
				state.records_read++;
			}
		} else if constexpr (KIND == ViafTableKind::OpenCitationsEdges) {
			viaf::OpenCitationsEdgeRow edge;
			if (viaf::ParseOpenCitationsCsvLine(line, edge)) {
				OutputRow row;
				row.kind = KIND;
				row.oc_edge = std::move(edge);
				state.pending_rows.push_back(std::move(row));
				state.records_read++;
			}
		} else if constexpr (IsScholarlyJsonKind(KIND)) {
			if (AppendScholarlyJsonLine(KIND, line, state.pending_rows)) {
				state.records_read++;
			}
		} else if constexpr (IsIsniKind(KIND)) {
			const bool has_open =
			    line.find("ISNIAssigned") != std::string::npos || line.find("ISNIUnassigned") != std::string::npos;
			const bool has_close =
			    line.find("</") != std::string::npos &&
			    (line.find("ISNIAssigned>") != std::string::npos || line.find("ISNIUnassigned>") != std::string::npos);
			if (!state.in_multiline_xml) {
				if (has_open && has_close) {
					std::vector<viaf::ParsedIsniRecord> parsed;
					try {
						viaf::ParseIsniRecordsXml(line.data(), line.size(), parsed);
					} catch (const viaf::XmlError &e) {
						throw InvalidInputException("viaf: malformed ISNI XML: %s", string(e.what()));
					}
					for (const auto &r : parsed) {
						AppendIsniRows(KIND, r, state.pending_rows);
						state.records_read++;
					}
				} else if (has_open) {
					state.pending_xml.assign(line);
					state.pending_xml.push_back('\n');
					state.in_multiline_xml = true;
				}
			} else {
				state.pending_xml.append(line);
				state.pending_xml.push_back('\n');
				if (state.pending_xml.size() > MAX_RECORD_BYTES) {
					throw InvalidInputException("viaf: ISNI XML exceeds maximum record size");
				}
				if (has_close) {
					std::vector<viaf::ParsedIsniRecord> parsed;
					try {
						viaf::ParseIsniRecordsXml(state.pending_xml.data(), state.pending_xml.size(), parsed);
					} catch (const viaf::XmlError &e) {
						throw InvalidInputException("viaf: malformed ISNI XML: %s", string(e.what()));
					}
					for (const auto &r : parsed) {
						AppendIsniRows(KIND, r, state.pending_rows);
						state.records_read++;
					}
					state.pending_xml.clear();
					state.in_multiline_xml = false;
				}
			}
		} else {
			if (!state.in_multiline_xml) {
				std::string_view payload = viaf::StripLinePrefix(line);
				if (payload.empty()) {
					continue;
				}
				// Strip UTF-8 BOM on the very first line if present.
				if (payload.size() >= 3 && static_cast<unsigned char>(payload[0]) == 0xEF &&
				    static_cast<unsigned char>(payload[1]) == 0xBB && static_cast<unsigned char>(payload[2]) == 0xBF) {
					payload.remove_prefix(3);
				}
				if (payload.find("VIAFCluster") != std::string_view::npos && ContainsClusterCloseTag(payload)) {
					std::vector<viaf::ParsedCluster> parsed;
					try {
						viaf::ParseClustersXml(payload.data(), payload.size(), parsed);
					} catch (const viaf::XmlError &e) {
						throw InvalidInputException("viaf: malformed cluster XML: %s", string(e.what()));
					}
					for (const auto &c : parsed) {
						AppendClusterRows(KIND, c, state.pending_rows);
						state.records_read++;
					}
				} else if (payload.find("VIAFCluster") != std::string_view::npos) {
					state.pending_xml.assign(payload.data(), payload.size());
					state.pending_xml.push_back('\n');
					state.in_multiline_xml = true;
				}
			} else {
				state.pending_xml.append(line);
				state.pending_xml.push_back('\n');
				if (state.pending_xml.size() > MAX_RECORD_BYTES) {
					throw InvalidInputException("viaf: cluster XML exceeds maximum record size");
				}
				if (ContainsClusterCloseTag(line)) {
					std::vector<viaf::ParsedCluster> parsed;
					try {
						viaf::ParseClustersXml(state.pending_xml.data(), state.pending_xml.size(), parsed);
					} catch (const viaf::XmlError &e) {
						throw InvalidInputException("viaf: malformed cluster XML: %s", string(e.what()));
					}
					for (const auto &c : parsed) {
						AppendClusterRows(KIND, c, state.pending_rows);
						state.records_read++;
					}
					state.pending_xml.clear();
					state.in_multiline_xml = false;
				}
			}
		}
	}

	ViafSetCardinality(output, out_count);
}

// ---------------------------------------------------------------------------
// ROR streaming top-level JSON object reader (handles JSON arrays & NDJSON)
// ---------------------------------------------------------------------------

struct StreamJsonObjectReader {
	unique_ptr<FileHandle> handle;
	char buf[READ_BUF_BYTES];
	size_t pos = 0;
	size_t end = 0;
	bool eof = false;
	bool checked_bom = false;

	bool NextObject(std::string &out) {
		out.clear();
		bool in_obj = false;
		bool in_str = false;
		bool escape = false;
		int depth = 0;
		while (true) {
			if (pos >= end) {
				if (eof) {
					if (in_obj) {
						throw InvalidInputException("viaf: truncated ROR JSON object at EOF");
					}
					return false;
				}
				const int64_t n = handle->Read(buf, sizeof(buf));
				if (n <= 0) {
					eof = true;
					continue;
				}
				pos = 0;
				end = static_cast<size_t>(n);
				if (!checked_bom) {
					checked_bom = true;
					if (end >= 3 && static_cast<unsigned char>(buf[0]) == 0xEF &&
					    static_cast<unsigned char>(buf[1]) == 0xBB && static_cast<unsigned char>(buf[2]) == 0xBF) {
						pos = 3;
					}
				}
				continue;
			}
			const char c = buf[pos++];
			if (!in_obj) {
				if (c == '{') {
					in_obj = true;
					depth = 1;
					out.push_back(c);
				}
				continue;
			}
			if (out.size() >= MAX_RECORD_BYTES) {
				throw InvalidInputException("viaf: ROR JSON object exceeds maximum record size");
			}
			out.push_back(c);
			if (in_str) {
				if (escape) {
					escape = false;
				} else if (c == '\\') {
					escape = true;
				} else if (c == '"') {
					in_str = false;
				}
			} else {
				if (c == '"') {
					in_str = true;
				} else if (c == '{') {
					depth++;
				} else if (c == '}') {
					depth--;
					if (depth == 0) {
						return true;
					}
				}
			}
		}
	}
};

struct RorFileGlobalState : public GlobalTableFunctionState {
	size_t file_idx = 0;
	bool has_open_file = false;
	StreamJsonObjectReader reader;
	std::deque<OutputRow> pending_rows;
	int64_t records_read = 0;
	bool done = false;
	vector<column_t> projection;

	idx_t MaxThreads() const override {
		return 1;
	}
};

static unique_ptr<GlobalTableFunctionState> ViafRorFileInit(ClientContext &, TableFunctionInitInput &input) {
	auto state = make_uniq<RorFileGlobalState>();
	if (input.CanRemoveFilterColumns()) {
		state->projection = input.column_indexes.empty() ? vector<column_t>() : input.column_ids;
	} else {
		state->projection = input.column_ids;
	}
	return std::move(state);
}

template <ViafTableKind KIND>
static void ViafRorFileScan(ClientContext &context, TableFunctionInput &data_p, DataChunk &output) {
	auto &bind = data_p.bind_data->Cast<ViafFileBindData<KIND>>();
	auto &state = data_p.global_state->Cast<RorFileGlobalState>();
	auto &fs = FileSystem::GetFileSystem(context);
	std::string obj_json;
	idx_t out_count = 0;

	while (out_count < STANDARD_VECTOR_SIZE) {
		if (!state.pending_rows.empty()) {
			WriteOutputRow(output, out_count++, state.pending_rows.front(),
			               state.projection.empty() ? nullptr : &state.projection);
			state.pending_rows.pop_front();
			continue;
		}
		if (state.done) {
			break;
		}
		if (bind.max_records >= 0 && state.records_read >= bind.max_records) {
			state.done = true;
			break;
		}
		if (!state.has_open_file) {
			if (state.file_idx >= bind.paths.size()) {
				state.done = true;
				break;
			}
			const auto &path = bind.paths[state.file_idx++];
			state.reader = StreamJsonObjectReader {};
			state.reader.handle = fs.OpenFile(path, FileFlags::FILE_FLAGS_READ | FileCompressionType::AUTO_DETECT);
			state.has_open_file = true;
		}
		if (!state.reader.NextObject(obj_json)) {
			state.has_open_file = false;
			continue;
		}
		AppendRorJson(KIND, obj_json, state.pending_rows);
		state.records_read++;
	}

	ViafSetCardinality(output, out_count);
}

// ---------------------------------------------------------------------------
// Lateral _xml / _json table functions (strings held in a DuckDB column)
// ---------------------------------------------------------------------------

struct ViafXmlLocalState : public LocalTableFunctionState {
	std::deque<OutputRow> pending;
	bool parsed = false;
};

template <ViafTableKind KIND>
static unique_ptr<FunctionData> ViafXmlBind(ClientContext &, TableFunctionBindInput &,
                                            vector<LogicalType> &return_types, ViafBindNames &names) {
	AddSchema(KIND, return_types, names);
	return nullptr;
}

static unique_ptr<LocalTableFunctionState> ViafXmlInitLocal(ExecutionContext &, TableFunctionInitInput &,
                                                            GlobalTableFunctionState *) {
	return make_uniq<ViafXmlLocalState>();
}

template <ViafTableKind KIND>
static OperatorResultType ViafXmlInOut(ExecutionContext &, TableFunctionInput &data_p, DataChunk &input,
                                       DataChunk &output) {
	auto &state = data_p.local_state->Cast<ViafXmlLocalState>();
	if (!state.parsed) {
		state.parsed = true;
		auto &col = input.data[0];
		for (idx_t i = 0; i < input.size(); i++) {
			auto val = col.GetValue(i);
			if (val.IsNull()) {
				continue;
			}
			string xml = val.GetValue<string>();
			if constexpr (IsRorKind(KIND)) {
				if (xml.empty()) {
					continue;
				}
				AppendRorJson(KIND, xml, state.pending);
			} else if constexpr (IsScholarlyJsonKind(KIND)) {
				AppendScholarlyJsonLine(KIND, xml, state.pending);
			} else if constexpr (IsIsniKind(KIND)) {
				if (xml.empty()) {
					continue;
				}
				std::vector<viaf::ParsedIsniRecord> parsed;
				try {
					viaf::ParseIsniRecordsXml(xml.data(), xml.size(), parsed);
				} catch (const viaf::XmlError &e) {
					throw InvalidInputException("viaf: malformed ISNI XML: %s", string(e.what()));
				}
				for (const auto &r : parsed) {
					AppendIsniRows(KIND, r, state.pending);
				}
			} else {
				std::string_view payload = viaf::StripLinePrefix(xml);
				if (payload.empty()) {
					continue;
				}
				std::vector<viaf::ParsedCluster> parsed;
				try {
					viaf::ParseClustersXml(payload.data(), payload.size(), parsed);
				} catch (const viaf::XmlError &e) {
					throw InvalidInputException("viaf: malformed cluster XML: %s", string(e.what()));
				}
				for (const auto &c : parsed) {
					AppendClusterRows(KIND, c, state.pending);
				}
			}
		}
	}
	if (state.pending.empty()) {
		ViafSetCardinality(output, 0);
		state.parsed = false;
		return OperatorResultType::NEED_MORE_INPUT;
	}
	idx_t out_count = 0;
	while (out_count < STANDARD_VECTOR_SIZE && !state.pending.empty()) {
		WriteOutputRow(output, out_count++, state.pending.front(), nullptr);
		state.pending.pop_front();
	}
	ViafSetCardinality(output, out_count);
	return OperatorResultType::HAVE_MORE_OUTPUT;
}

// ---------------------------------------------------------------------------
// Registration
// ---------------------------------------------------------------------------

template <ViafTableKind KIND>
static void RegisterFileReader(ExtensionLoader &loader, const char *name, const char *reader_type) {
	TableFunction fn(name, {LogicalType::VARCHAR}, ViafFileScan<KIND>, ViafFileBind<KIND>, ViafFileInit);
	fn.projection_pushdown = true;
	ViafAddNamedParameter(fn, "max_records", LogicalType::BIGINT);
	ViafRegisterReader(loader, std::move(fn), name, reader_type);
}

template <ViafTableKind KIND>
static void RegisterRorReader(ExtensionLoader &loader, const char *name, const char *reader_type) {
	TableFunction fn(name, {LogicalType::VARCHAR}, ViafRorFileScan<KIND>, ViafFileBind<KIND>, ViafRorFileInit);
	fn.projection_pushdown = true;
	ViafAddNamedParameter(fn, "max_records", LogicalType::BIGINT);
	ViafRegisterReader(loader, std::move(fn), name, reader_type);
}

template <ViafTableKind KIND>
static void RegisterXmlTwin(ExtensionLoader &loader, const char *name) {
	TableFunction fn(name, {LogicalType::VARCHAR}, nullptr, ViafXmlBind<KIND>, nullptr, ViafXmlInitLocal);
	fn.in_out_function = ViafXmlInOut<KIND>;
	loader.RegisterFunction(std::move(fn));
}

static void LoadInternal(ExtensionLoader &loader) {
	ViafRegisterScalar(loader, ScalarFunction("viaf_valid", {LogicalType::VARCHAR}, LogicalType::BOOLEAN, ViafValidFun),
	                   false);
	ViafRegisterScalar(loader,
	                   ScalarFunction("viaf_normalize", {LogicalType::VARCHAR}, LogicalType::VARCHAR, ViafNormalizeFun),
	                   false);
	ViafRegisterScalar(loader, ScalarFunction("viaf_uri", {LogicalType::VARCHAR}, LogicalType::VARCHAR, ViafUriFun),
	                   false);
	ViafRegisterScalar(
	    loader, ScalarFunction("viaf_match_key", {LogicalType::VARCHAR}, LogicalType::VARCHAR, ViafMatchKeyFun), false);

	ViafRegisterScalar(loader, ScalarFunction("isni_valid", {LogicalType::VARCHAR}, LogicalType::BOOLEAN, IsniValidFun),
	                   false);
	ViafRegisterScalar(loader,
	                   ScalarFunction("isni_normalize", {LogicalType::VARCHAR}, LogicalType::VARCHAR, IsniNormalizeFun),
	                   false);
	ViafRegisterScalar(loader, ScalarFunction("isni_uri", {LogicalType::VARCHAR}, LogicalType::VARCHAR, IsniUriFun),
	                   false);

	ViafRegisterScalar(loader, ScalarFunction("ror_valid", {LogicalType::VARCHAR}, LogicalType::BOOLEAN, RorValidFun),
	                   false);
	ViafRegisterScalar(
	    loader, ScalarFunction("ror_normalize", {LogicalType::VARCHAR}, LogicalType::VARCHAR, RorNormalizeFun), false);
	ViafRegisterScalar(loader, ScalarFunction("ror_uri", {LogicalType::VARCHAR}, LogicalType::VARCHAR, RorUriFun),
	                   false);
	ViafRegisterScalar(
	    loader, ScalarFunction("ror_match_key", {LogicalType::VARCHAR}, LogicalType::VARCHAR, ViafMatchKeyFun), false);

	ViafRegisterScalar(loader, ScalarFunction("doi_valid", {LogicalType::VARCHAR}, LogicalType::BOOLEAN, DoiValidFun),
	                   false);
	ViafRegisterScalar(
	    loader, ScalarFunction("doi_normalize", {LogicalType::VARCHAR}, LogicalType::VARCHAR, DoiNormalizeFun), false);
	ViafRegisterScalar(loader, ScalarFunction("doi_uri", {LogicalType::VARCHAR}, LogicalType::VARCHAR, DoiUriFun),
	                   false);
	ViafRegisterScalar(loader, ScalarFunction("oci_valid", {LogicalType::VARCHAR}, LogicalType::BOOLEAN, OciValidFun),
	                   false);
	ViafRegisterScalar(loader, ScalarFunction("omid_valid", {LogicalType::VARCHAR}, LogicalType::BOOLEAN, OmidValidFun),
	                   false);
	ViafRegisterScalar(loader, ScalarFunction("pmid_valid", {LogicalType::VARCHAR}, LogicalType::BOOLEAN, PmidValidFun),
	                   false);
	ViafRegisterScalar(loader,
	                   ScalarFunction("pmid_normalize", {LogicalType::VARCHAR}, LogicalType::VARCHAR, PmidNormalizeFun),
	                   false);
	ViafRegisterScalar(
	    loader, ScalarFunction("arxiv_normalize", {LogicalType::VARCHAR}, LogicalType::VARCHAR, ArxivNormalizeFun),
	    false);
	ViafRegisterScalar(loader, ScalarFunction("issn_valid", {LogicalType::VARCHAR}, LogicalType::BOOLEAN, IssnValidFun),
	                   false);
	ViafRegisterScalar(loader,
	                   ScalarFunction("issn_normalize", {LogicalType::VARCHAR}, LogicalType::VARCHAR, IssnNormalizeFun),
	                   false);
	ViafRegisterScalar(loader,
	                   ScalarFunction("openalex_valid", {LogicalType::VARCHAR}, LogicalType::BOOLEAN, OpenAlexValidFun),
	                   false);
	ViafRegisterScalar(
	    loader,
	    ScalarFunction("openalex_normalize", {LogicalType::VARCHAR}, LogicalType::VARCHAR, OpenAlexNormalizeFun),
	    false);
	ViafRegisterScalar(
	    loader, ScalarFunction("openalex_abstract", {LogicalType::VARCHAR}, LogicalType::VARCHAR, OpenAlexAbstractFun),
	    false);

	RegisterFileReader<ViafTableKind::Clusters>(loader, "viaf_clusters", "viaf_clusters");
	RegisterFileReader<ViafTableKind::Headings>(loader, "viaf_headings", "viaf_headings");
	RegisterFileReader<ViafTableKind::Sources>(loader, "viaf_sources", "viaf_sources");
	RegisterFileReader<ViafTableKind::Works>(loader, "viaf_works", "viaf_works");
	RegisterFileReader<ViafTableKind::Redirects>(loader, "viaf_redirects", "viaf_redirects");
	RegisterFileReader<ViafTableKind::Links>(loader, "viaf_links", "viaf_links");

	RegisterFileReader<ViafTableKind::IsniRecords>(loader, "isni_records", "isni_records");
	RegisterFileReader<ViafTableKind::IsniNames>(loader, "isni_names", "isni_names");
	RegisterFileReader<ViafTableKind::IsniSources>(loader, "isni_sources", "isni_sources");
	RegisterFileReader<ViafTableKind::IsniCreations>(loader, "isni_creations", "isni_creations");

	RegisterRorReader<ViafTableKind::RorOrgs>(loader, "ror_orgs", "ror_orgs");
	RegisterRorReader<ViafTableKind::RorNames>(loader, "ror_names", "ror_names");
	RegisterRorReader<ViafTableKind::RorExternalIds>(loader, "ror_external_ids", "ror_external_ids");
	RegisterRorReader<ViafTableKind::RorRelationships>(loader, "ror_relationships", "ror_relationships");
	RegisterRorReader<ViafTableKind::RorLocations>(loader, "ror_locations", "ror_locations");
	RegisterRorReader<ViafTableKind::RorDomains>(loader, "ror_domains", "ror_domains");

	RegisterFileReader<ViafTableKind::CrossrefWorks>(loader, "crossref_works", "crossref_works");
	RegisterFileReader<ViafTableKind::CrossrefAuthors>(loader, "crossref_authors", "crossref_authors");
	RegisterFileReader<ViafTableKind::DataciteRecords>(loader, "datacite_records", "datacite_records");
	RegisterFileReader<ViafTableKind::DataciteCreators>(loader, "datacite_creators", "datacite_creators");
	RegisterFileReader<ViafTableKind::S2agPapers>(loader, "s2ag_papers", "s2ag_papers");
	RegisterFileReader<ViafTableKind::OpenAlexWorks>(loader, "openalex_works", "openalex_works");
	RegisterFileReader<ViafTableKind::OpenCitationsEdges>(loader, "opencitations_edges", "opencitations_edges");

	RegisterXmlTwin<ViafTableKind::Clusters>(loader, "viaf_clusters_xml");
	RegisterXmlTwin<ViafTableKind::Headings>(loader, "viaf_headings_xml");
	RegisterXmlTwin<ViafTableKind::Sources>(loader, "viaf_sources_xml");
	RegisterXmlTwin<ViafTableKind::Works>(loader, "viaf_works_xml");
	RegisterXmlTwin<ViafTableKind::Redirects>(loader, "viaf_redirects_xml");

	RegisterXmlTwin<ViafTableKind::IsniRecords>(loader, "isni_records_xml");
	RegisterXmlTwin<ViafTableKind::IsniNames>(loader, "isni_names_xml");
	RegisterXmlTwin<ViafTableKind::IsniSources>(loader, "isni_sources_xml");
	RegisterXmlTwin<ViafTableKind::IsniCreations>(loader, "isni_creations_xml");

	RegisterXmlTwin<ViafTableKind::RorOrgs>(loader, "ror_orgs_json");
	RegisterXmlTwin<ViafTableKind::RorNames>(loader, "ror_names_json");
	RegisterXmlTwin<ViafTableKind::RorExternalIds>(loader, "ror_external_ids_json");
	RegisterXmlTwin<ViafTableKind::RorRelationships>(loader, "ror_relationships_json");
	RegisterXmlTwin<ViafTableKind::RorLocations>(loader, "ror_locations_json");
	RegisterXmlTwin<ViafTableKind::RorDomains>(loader, "ror_domains_json");

	RegisterXmlTwin<ViafTableKind::CrossrefWorks>(loader, "crossref_works_json");
	RegisterXmlTwin<ViafTableKind::CrossrefAuthors>(loader, "crossref_authors_json");
	RegisterXmlTwin<ViafTableKind::DataciteRecords>(loader, "datacite_records_json");
	RegisterXmlTwin<ViafTableKind::DataciteCreators>(loader, "datacite_creators_json");
	RegisterXmlTwin<ViafTableKind::S2agPapers>(loader, "s2ag_papers_json");
	RegisterXmlTwin<ViafTableKind::OpenAlexWorks>(loader, "openalex_works_json");
}

void ViafExtension::Load(ExtensionLoader &loader) {
	LoadInternal(loader);
}

std::string ViafExtension::Name() {
	return "viaf";
}

std::string ViafExtension::Version() const {
#ifdef EXT_VERSION_VIAF
	return EXT_VERSION_VIAF;
#else
	return "";
#endif
}

} // namespace duckdb

extern "C" {

DUCKDB_CPP_EXTENSION_ENTRY(viaf, loader) {
	duckdb::LoadInternal(loader);
}
}
