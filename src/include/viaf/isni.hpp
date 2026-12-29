#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace viaf {

//! Normalizes an ISNI identifier (ISO 27729) to its canonical 16-character
//! compact uppercase form (e.g. `0000000121032683` or `...X`). Accepts spaces,
//! hyphens, `isni:` prefixes, and `http(s)://[www.]isni.org/[isni/]` URLs.
//! Validates the ISO/IEC 7064 MOD 11-2 check character. Returns false if invalid.
bool NormalizeIsni(std::string_view input, std::string &out);

//! Returns true if input is a syntactically and checksum-valid ISNI.
bool IsValidIsni(std::string_view input);

//! Builds the canonical HTTPS ISNI URI (`https://isni.org/isni/<16-char>`).
bool CanonicalIsniUri(std::string_view input, std::string &out);

struct IsniRecordRow {
	std::string isni;
	std::string entity_type;
	std::string status;
	std::string birth_date;
	std::string death_date;
	std::string nationality;
	int64_t name_count = 0;
	int64_t source_count = 0;
	int64_t creation_count = 0;
	std::string merged_to;
};

struct IsniNameRow {
	std::string isni;
	std::string name;
	std::string name_type;
	bool is_preferred = false;
	std::string script;
	std::string match_key;
};

struct IsniSourceRow {
	std::string isni;
	std::string source_code;
	std::string local_id;
	std::string uri;
};

struct IsniCreationRow {
	std::string isni;
	std::string title;
	std::string role;
	std::string medium;
};

struct ParsedIsniRecord {
	IsniRecordRow record;
	std::vector<IsniNameRow> names;
	std::vector<IsniSourceRow> sources;
	std::vector<IsniCreationRow> creations;
};

//! Parses one or more ISO 27729 / ISNI-IA XML records (`<responseRecord>`,
//! `<ISNIAssigned>`, or `<ISNIUnassigned>`). Throws XmlError on malformed XML.
void ParseIsniRecordsXml(const char *data, size_t len, std::vector<ParsedIsniRecord> &out);

} // namespace viaf
