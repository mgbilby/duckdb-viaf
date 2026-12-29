#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace viaf {

struct ClusterRow {
	std::string viaf_id;
	std::string name_type;
	std::string birth_date;
	std::string death_date;
	std::string date_type;
	std::string nationalities;
	std::string languages;
	int64_t source_count = 0;
	int64_t heading_count = 0;
	int64_t work_count = 0;
	std::string redirect_to;
};

struct HeadingRow {
	std::string viaf_id;
	std::string heading;
	bool is_main = false;
	std::string name_type;
	std::string sources;
	std::string languages;
	std::string scripts;
	std::string match_key;
};

struct SourceRow {
	std::string viaf_id;
	std::string source_code;
	std::string local_id;
	std::string nsid;
	std::string raw_id;
};

struct WorkRow {
	std::string viaf_id;
	std::string title;
	std::string sources;
};

struct RedirectRow {
	std::string old_viaf_id;
	std::string new_viaf_id;
};

struct LinkRow {
	std::string viaf_id;
	std::string source_code;
	std::string local_id;
	std::string uri;
};

struct ParsedCluster {
	ClusterRow cluster;
	std::vector<HeadingRow> headings;
	std::vector<SourceRow> sources;
	std::vector<WorkRow> works;
	std::vector<RedirectRow> redirects;
};

//! Strips an optional bulk-dump `<viaf_id>\t` prefix from a single line and
//! returns the XML payload view (starting at `<`). Returns empty if the line
//! is blank or contains no XML tag.
std::string_view StripLinePrefix(std::string_view line);

//! Parses a single `<VIAFCluster>` XML fragment (with or without namespace
//! prefixes such as `ns1:`, and with or without a leading `<id>\t` dump prefix).
//! Throws XmlError on malformed XML markup or unsupported/invalid entity references.
void ParseClusterXml(const char *data, size_t len, ParsedCluster &out);

//! Parses one or more `<VIAFCluster>` elements from a multi-line or
//! one-record-per-line XML buffer (appending into `out`).
void ParseClustersXml(const char *data, size_t len, std::vector<ParsedCluster> &out);

//! Parses one line from OCLC's `viaf-links.txt` tab-separated correspondence
//! dump (`<viaf_id_or_uri>\t<source_code|local_id_or_uri>`). Returns false for
//! blank, comment, or malformed lines.
bool ParseLinkLine(std::string_view line, LinkRow &out);

} // namespace viaf
