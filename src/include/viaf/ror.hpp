#pragma once

#include "viaf/json.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace viaf {

//! Normalizes a ROR identifier to its canonical 9-character lowercase form
//! (e.g. `00pjdza24`). Accepts bare IDs, `ror:` prefixes, and `http(s)://`
//! `ror.org/` URLs. Validates Crockford Base32 characters and ISO/IEC 7064
//! MOD 97-10 check digits. Returns false if invalid.
bool NormalizeRorId(std::string_view input, std::string &out);

//! Returns true if input is a syntactically and checksum-valid ROR ID.
bool IsValidRorId(std::string_view input);

//! Builds the canonical HTTPS ROR URI (`https://ror.org/<id>`).
bool CanonicalRorUri(std::string_view input, std::string &out);

struct RorOrgRow {
	std::string ror_id;
	std::string display_name;
	std::string status;
	std::string types;
	bool has_established = false;
	int64_t established = 0;
	std::string country_code;
	std::string country_name;
	std::string city;
	std::string website;
	std::string wikipedia;
	std::string domains;
	std::string created_date;
	std::string modified_date;
	std::string schema_version;
	int64_t name_count = 0;
	int64_t external_id_count = 0;
	int64_t relationship_count = 0;
	int64_t location_count = 0;
};

struct RorNameRow {
	std::string ror_id;
	std::string name;
	std::string types;
	std::string lang;
	bool is_display = false;
	std::string match_key;
};

struct RorExternalIdRow {
	std::string ror_id;
	std::string id_type;
	std::string external_id;
	bool is_preferred = false;
};

struct RorRelationshipRow {
	std::string ror_id;
	std::string rel_type;
	std::string related_ror_id;
	std::string label;
};

struct RorLocationRow {
	std::string ror_id;
	bool has_geonames_id = false;
	int64_t geonames_id = 0;
	std::string name;
	std::string subdivision_code;
	std::string subdivision_name;
	std::string country_code;
	std::string country_name;
	std::string continent_code;
	std::string continent_name;
	bool has_lat = false;
	double lat = 0.0;
	bool has_lng = false;
	double lng = 0.0;
};

struct RorDomainRow {
	std::string ror_id;
	std::string domain;
};

struct ParsedRorOrg {
	RorOrgRow org;
	std::vector<RorNameRow> names;
	std::vector<RorExternalIdRow> external_ids;
	std::vector<RorRelationshipRow> relationships;
	std::vector<RorLocationRow> locations;
	std::vector<RorDomainRow> domains;
};

//! Converts one parsed ROR JSON object (Schema v2.0/v2.1 or legacy v1.0) into
//! normalized relational rows. Throws JsonError if the root is not an object.
ParsedRorOrg ParseRorOrgObject(const JsonValue &obj);

//! Parses a JSON string representing a single ROR record object or an array of
//! ROR record objects. Strips an optional UTF-8 BOM. Throws JsonError on error.
void ParseRorOrgsJson(std::string_view input, std::vector<ParsedRorOrg> &out);

} // namespace viaf
