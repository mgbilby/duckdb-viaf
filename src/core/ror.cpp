#include "viaf/ror.hpp"

#include "viaf/id.hpp"

#include <cmath>

namespace viaf {

namespace {

constexpr const char *ROR_ALPHABET = "0123456789abcdefghjkmnpqrstvwxyz";

char AsciiLower(char c) {
	if (c >= 'A' && c <= 'Z') {
		return static_cast<char>(c - 'A' + 'a');
	}
	return c;
}

bool StartsWithIgnoreCase(std::string_view s, std::string_view prefix) {
	if (s.size() < prefix.size()) {
		return false;
	}
	for (size_t i = 0; i < prefix.size(); i++) {
		if (AsciiLower(s[i]) != AsciiLower(prefix[i])) {
			return false;
		}
	}
	return true;
}

std::string_view TrimWs(std::string_view s) {
	while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n')) {
		s.remove_prefix(1);
	}
	while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) {
		s.remove_suffix(1);
	}
	return s;
}

int AlphabetPos(char c) {
	for (int i = 0; i < 32; i++) {
		if (ROR_ALPHABET[i] == c) {
			return i;
		}
	}
	return -1;
}

std::string GetString(const JsonValue &obj, const char *key) {
	const JsonValue *v = obj.Get(key);
	if (!v || !v->IsString()) {
		return {};
	}
	return v->str_val;
}

std::string JoinStrings(const std::vector<std::string> &items) {
	std::string out;
	for (size_t i = 0; i < items.size(); i++) {
		if (i > 0) {
			out.append("; ");
		}
		out.append(items[i]);
	}
	return out;
}

std::string LowerAscii(std::string_view s) {
	std::string out;
	out.reserve(s.size());
	for (char c : s) {
		out.push_back(AsciiLower(c));
	}
	return out;
}

std::string ExtractStringArrayJoined(const JsonValue *arr) {
	if (!arr || !arr->IsArray()) {
		return {};
	}
	std::vector<std::string> vals;
	for (const auto &item : arr->arr_val) {
		if (item.IsString() && !item.str_val.empty()) {
			vals.push_back(item.str_val);
		}
	}
	return JoinStrings(vals);
}

void ParseNamesV2(const JsonValue &obj, ParsedRorOrg &parsed) {
	const JsonValue *names = obj.Get("names");
	if (!names || !names->IsArray()) {
		return;
	}
	for (const auto &item : names->arr_val) {
		if (!item.IsObject()) {
			continue;
		}
		std::string val = GetString(item, "value");
		if (val.empty()) {
			continue;
		}
		RorNameRow row;
		row.ror_id = parsed.org.ror_id;
		row.name = val;
		row.lang = GetString(item, "lang");
		std::vector<std::string> tlist;
		const JsonValue *types = item.Get("types");
		if (types && types->IsArray()) {
			for (const auto &tv : types->arr_val) {
				if (tv.IsString() && !tv.str_val.empty()) {
					tlist.push_back(tv.str_val);
					if (tv.str_val == "ror_display") {
						row.is_display = true;
					}
				}
			}
		}
		row.types = JoinStrings(tlist);
		row.match_key = MatchKey(val);
		if (row.is_display && parsed.org.display_name.empty()) {
			parsed.org.display_name = val;
		}
		parsed.names.push_back(std::move(row));
	}
}

void ParseNamesV1(const JsonValue &obj, ParsedRorOrg &parsed) {
	const std::string primary = GetString(obj, "name");
	if (!primary.empty()) {
		RorNameRow row;
		row.ror_id = parsed.org.ror_id;
		row.name = primary;
		row.types = "ror_display";
		row.is_display = true;
		row.match_key = MatchKey(primary);
		parsed.org.display_name = primary;
		parsed.names.push_back(std::move(row));
	}
	const auto push_str_arr = [&](const char *field, const char *kind) {
		const JsonValue *arr = obj.Get(field);
		if (!arr || !arr->IsArray()) {
			return;
		}
		for (const auto &it : arr->arr_val) {
			if (!it.IsString() || it.str_val.empty()) {
				continue;
			}
			RorNameRow row;
			row.ror_id = parsed.org.ror_id;
			row.name = it.str_val;
			row.types = kind;
			row.match_key = MatchKey(it.str_val);
			parsed.names.push_back(std::move(row));
		}
	};
	push_str_arr("aliases", "alias");
	push_str_arr("acronyms", "acronym");
	const JsonValue *labels = obj.Get("labels");
	if (labels && labels->IsArray()) {
		for (const auto &lbl : labels->arr_val) {
			if (!lbl.IsObject()) {
				continue;
			}
			const std::string val = GetString(lbl, "label");
			if (val.empty()) {
				continue;
			}
			RorNameRow row;
			row.ror_id = parsed.org.ror_id;
			row.name = val;
			row.types = "label";
			row.lang = GetString(lbl, "iso639");
			row.match_key = MatchKey(val);
			parsed.names.push_back(std::move(row));
		}
	}
}

void ParseExternalIdsV2(const JsonValue *ext, ParsedRorOrg &parsed) {
	if (!ext || !ext->IsArray()) {
		return;
	}
	for (const auto &item : ext->arr_val) {
		if (!item.IsObject()) {
			continue;
		}
		const std::string id_type = LowerAscii(GetString(item, "type"));
		if (id_type.empty()) {
			continue;
		}
		const std::string preferred = GetString(item, "preferred");
		bool emitted_preferred = false;
		const JsonValue *all = item.Get("all");
		if (all && all->IsArray()) {
			for (const auto &val : all->arr_val) {
				if (!val.IsString() || val.str_val.empty()) {
					continue;
				}
				RorExternalIdRow row;
				row.ror_id = parsed.org.ror_id;
				row.id_type = id_type;
				row.external_id = val.str_val;
				row.is_preferred = (!preferred.empty() && val.str_val == preferred);
				if (row.is_preferred) {
					emitted_preferred = true;
				}
				parsed.external_ids.push_back(std::move(row));
			}
		}
		if (!preferred.empty() && !emitted_preferred) {
			RorExternalIdRow row;
			row.ror_id = parsed.org.ror_id;
			row.id_type = id_type;
			row.external_id = preferred;
			row.is_preferred = true;
			parsed.external_ids.push_back(std::move(row));
		}
	}
}

void ParseExternalIdsV1(const JsonValue *ext, ParsedRorOrg &parsed) {
	if (!ext || !ext->IsObject()) {
		return;
	}
	for (const auto &kv : ext->obj_val) {
		const std::string id_type = LowerAscii(kv.first);
		if (!kv.second.IsObject()) {
			continue;
		}
		const std::string preferred = GetString(kv.second, "preferred");
		bool emitted_preferred = false;
		const JsonValue *all = kv.second.Get("all");
		if (all && all->IsArray()) {
			for (const auto &val : all->arr_val) {
				if (!val.IsString() || val.str_val.empty()) {
					continue;
				}
				RorExternalIdRow row;
				row.ror_id = parsed.org.ror_id;
				row.id_type = id_type;
				row.external_id = val.str_val;
				row.is_preferred = (!preferred.empty() && val.str_val == preferred);
				if (row.is_preferred) {
					emitted_preferred = true;
				}
				parsed.external_ids.push_back(std::move(row));
			}
		} else if (all && all->IsString() && !all->str_val.empty()) {
			RorExternalIdRow row;
			row.ror_id = parsed.org.ror_id;
			row.id_type = id_type;
			row.external_id = all->str_val;
			row.is_preferred = (!preferred.empty() && all->str_val == preferred);
			if (row.is_preferred) {
				emitted_preferred = true;
			}
			parsed.external_ids.push_back(std::move(row));
		}
		if (!preferred.empty() && !emitted_preferred) {
			RorExternalIdRow row;
			row.ror_id = parsed.org.ror_id;
			row.id_type = id_type;
			row.external_id = preferred;
			row.is_preferred = true;
			parsed.external_ids.push_back(std::move(row));
		}
	}
}

void ParseLocationsV2(const JsonValue &obj, ParsedRorOrg &parsed) {
	const JsonValue *locs = obj.Get("locations");
	if (!locs || !locs->IsArray()) {
		return;
	}
	for (const auto &loc : locs->arr_val) {
		if (!loc.IsObject()) {
			continue;
		}
		RorLocationRow row;
		row.ror_id = parsed.org.ror_id;
		if (const JsonValue *gid = loc.Get("geonames_id"); gid && gid->IsNumber()) {
			row.has_geonames_id = true;
			row.geonames_id = gid->has_int ? gid->int_val : static_cast<int64_t>(gid->num_val);
		}
		if (const JsonValue *det = loc.Get("geonames_details"); det && det->IsObject()) {
			row.name = GetString(*det, "name");
			row.subdivision_code = GetString(*det, "country_subdivision_code");
			row.subdivision_name = GetString(*det, "country_subdivision_name");
			row.country_code = GetString(*det, "country_code");
			row.country_name = GetString(*det, "country_name");
			row.continent_code = GetString(*det, "continent_code");
			row.continent_name = GetString(*det, "continent_name");
			if (const JsonValue *lat = det->Get("lat"); lat && lat->IsNumber() && std::isfinite(lat->num_val)) {
				row.has_lat = true;
				row.lat = lat->num_val;
			}
			if (const JsonValue *lng = det->Get("lng"); lng && lng->IsNumber() && std::isfinite(lng->num_val)) {
				row.has_lng = true;
				row.lng = lng->num_val;
			}
		}
		if (parsed.locations.empty()) {
			parsed.org.country_code = row.country_code;
			parsed.org.country_name = row.country_name;
			parsed.org.city = row.name;
		}
		parsed.locations.push_back(std::move(row));
	}
}

void ParseLocationsV1(const JsonValue &obj, ParsedRorOrg &parsed) {
	std::string v1_cc;
	std::string v1_cn;
	if (const JsonValue *country = obj.Get("country"); country && country->IsObject()) {
		v1_cc = GetString(*country, "country_code");
		v1_cn = GetString(*country, "country_name");
	}
	const JsonValue *addrs = obj.Get("addresses");
	if (addrs && addrs->IsArray()) {
		for (const auto &a : addrs->arr_val) {
			if (!a.IsObject()) {
				continue;
			}
			RorLocationRow row;
			row.ror_id = parsed.org.ror_id;
			if (const JsonValue *geo = a.Get("geonames_city"); geo && geo->IsObject()) {
				if (const JsonValue *gid = geo->Get("id"); gid && gid->IsNumber()) {
					row.has_geonames_id = true;
					row.geonames_id = gid->has_int ? gid->int_val : static_cast<int64_t>(gid->num_val);
				}
				if (const JsonValue *adm1 = geo->Get("geonames_admin1"); adm1 && adm1->IsObject()) {
					row.subdivision_code = GetString(*adm1, "code");
					row.subdivision_name = GetString(*adm1, "name");
				}
			}
			row.name = GetString(a, "city");
			row.country_code = v1_cc;
			row.country_name = v1_cn;
			if (const JsonValue *lat = a.Get("lat"); lat && lat->IsNumber() && std::isfinite(lat->num_val)) {
				row.has_lat = true;
				row.lat = lat->num_val;
			}
			if (const JsonValue *lng = a.Get("lng"); lng && lng->IsNumber() && std::isfinite(lng->num_val)) {
				row.has_lng = true;
				row.lng = lng->num_val;
			}
			if (parsed.locations.empty()) {
				parsed.org.country_code = row.country_code;
				parsed.org.country_name = row.country_name;
				parsed.org.city = row.name;
			}
			parsed.locations.push_back(std::move(row));
		}
	}
	if (parsed.locations.empty() && (!v1_cc.empty() || !v1_cn.empty())) {
		parsed.org.country_code = v1_cc;
		parsed.org.country_name = v1_cn;
	}
}

void ParseLinks(const JsonValue &obj, ParsedRorOrg &parsed) {
	const JsonValue *links = obj.Get("links");
	if (links && links->IsArray()) {
		for (const auto &it : links->arr_val) {
			if (it.IsObject()) {
				const std::string t = LowerAscii(GetString(it, "type"));
				const std::string v = GetString(it, "value");
				if (t == "website" && parsed.org.website.empty()) {
					parsed.org.website = v;
				} else if (t == "wikipedia" && parsed.org.wikipedia.empty()) {
					parsed.org.wikipedia = v;
				}
			} else if (it.IsString() && !it.str_val.empty() && parsed.org.website.empty()) {
				parsed.org.website = it.str_val;
			}
		}
	}
	if (parsed.org.wikipedia.empty()) {
		parsed.org.wikipedia = GetString(obj, "wikipedia_url");
	}
}

void ParseRelationships(const JsonValue &obj, ParsedRorOrg &parsed) {
	const JsonValue *rels = obj.Get("relationships");
	if (!rels || !rels->IsArray()) {
		return;
	}
	for (const auto &rel : rels->arr_val) {
		if (!rel.IsObject()) {
			continue;
		}
		RorRelationshipRow row;
		row.ror_id = parsed.org.ror_id;
		row.rel_type = LowerAscii(GetString(rel, "type"));
		const std::string raw_id = GetString(rel, "id");
		if (!NormalizeRorId(raw_id, row.related_ror_id)) {
			row.related_ror_id = raw_id;
		}
		row.label = GetString(rel, "label");
		if (!row.related_ror_id.empty() || !row.label.empty()) {
			parsed.relationships.push_back(std::move(row));
		}
	}
}

void ParseDomains(const JsonValue &obj, ParsedRorOrg &parsed) {
	const JsonValue *doms = obj.Get("domains");
	if (!doms || !doms->IsArray()) {
		return;
	}
	std::vector<std::string> list;
	for (const auto &d : doms->arr_val) {
		if (d.IsString() && !d.str_val.empty()) {
			RorDomainRow row;
			row.ror_id = parsed.org.ror_id;
			row.domain = LowerAscii(d.str_val);
			list.push_back(row.domain);
			parsed.domains.push_back(std::move(row));
		}
	}
	parsed.org.domains = JoinStrings(list);
}

} // namespace

bool NormalizeRorId(std::string_view input, std::string &out) {
	out.clear();
	std::string_view s = TrimWs(input);
	static constexpr std::string_view PREFIXES[] = {
	    "https://www.ror.org/", "http://www.ror.org/", "https://ror.org/", "http://ror.org/", "ror:",
	};
	for (std::string_view p : PREFIXES) {
		if (StartsWithIgnoreCase(s, p)) {
			s.remove_prefix(p.size());
			break;
		}
	}
	s = TrimWs(s);
	const size_t cut = s.find_first_of("/?#");
	if (cut != std::string_view::npos) {
		s = s.substr(0, cut);
	}
	if (s.size() != 9 || s[0] != '0') {
		return false;
	}
	std::string norm;
	norm.reserve(9);
	for (char c : s) {
		norm.push_back(AsciiLower(c));
	}
	if (norm[7] < '0' || norm[7] > '9' || norm[8] < '0' || norm[8] > '9') {
		return false;
	}
	uint64_t value = 0;
	for (size_t i = 0; i < 7; i++) {
		const int pos = AlphabetPos(norm[i]);
		if (pos < 0) {
			return false;
		}
		value = value * 32u + static_cast<uint64_t>(pos);
	}
	const uint64_t expected = 98u - ((value * 100u) % 97u);
	const uint64_t actual = static_cast<uint64_t>(norm[7] - '0') * 10u + static_cast<uint64_t>(norm[8] - '0');
	if (actual != expected) {
		return false;
	}
	out = std::move(norm);
	return true;
}

bool IsValidRorId(std::string_view input) {
	std::string tmp;
	return NormalizeRorId(input, tmp);
}

bool CanonicalRorUri(std::string_view input, std::string &out) {
	std::string id;
	if (!NormalizeRorId(input, id)) {
		out.clear();
		return false;
	}
	out = "https://ror.org/" + id;
	return true;
}

ParsedRorOrg ParseRorOrgObject(const JsonValue &obj) {
	if (!obj.IsObject()) {
		throw JsonError("expected ROR record JSON object");
	}
	ParsedRorOrg parsed;
	const std::string raw_id = GetString(obj, "id");
	if (!NormalizeRorId(raw_id, parsed.org.ror_id)) {
		parsed.org.ror_id = raw_id;
	}
	parsed.org.status = LowerAscii(GetString(obj, "status"));
	parsed.org.types = ExtractStringArrayJoined(obj.Get("types"));
	if (const JsonValue *est = obj.Get("established"); est && est->IsNumber() && std::isfinite(est->num_val)) {
		parsed.org.has_established = true;
		parsed.org.established = est->has_int ? est->int_val : static_cast<int64_t>(est->num_val);
	}
	if (const JsonValue *admin = obj.Get("admin"); admin && admin->IsObject()) {
		if (const JsonValue *created = admin->Get("created"); created && created->IsObject()) {
			parsed.org.created_date = GetString(*created, "date");
			parsed.org.schema_version = GetString(*created, "schema_version");
		}
		if (const JsonValue *mod = admin->Get("last_modified"); mod && mod->IsObject()) {
			parsed.org.modified_date = GetString(*mod, "date");
			const std::string mv = GetString(*mod, "schema_version");
			if (!mv.empty()) {
				parsed.org.schema_version = mv;
			}
		}
	}

	if (obj.Get("names") != nullptr) {
		ParseNamesV2(obj, parsed);
	} else {
		ParseNamesV1(obj, parsed);
		if (parsed.org.schema_version.empty()) {
			parsed.org.schema_version = "1.0";
		}
	}
	if (parsed.org.display_name.empty() && !parsed.names.empty()) {
		parsed.org.display_name = parsed.names.front().name;
	}

	const JsonValue *ext = obj.Get("external_ids");
	if (ext && ext->IsArray()) {
		ParseExternalIdsV2(ext, parsed);
	} else {
		ParseExternalIdsV1(ext, parsed);
	}

	if (obj.Get("locations") != nullptr) {
		ParseLocationsV2(obj, parsed);
	} else {
		ParseLocationsV1(obj, parsed);
	}

	ParseLinks(obj, parsed);
	ParseRelationships(obj, parsed);
	ParseDomains(obj, parsed);

	parsed.org.name_count = static_cast<int64_t>(parsed.names.size());
	parsed.org.external_id_count = static_cast<int64_t>(parsed.external_ids.size());
	parsed.org.relationship_count = static_cast<int64_t>(parsed.relationships.size());
	parsed.org.location_count = static_cast<int64_t>(parsed.locations.size());
	return parsed;
}

void ParseRorOrgsJson(std::string_view input, std::vector<ParsedRorOrg> &out) {
	JsonValue root = ParseJson(input);
	if (root.IsArray()) {
		for (const auto &item : root.arr_val) {
			if (!item.IsObject()) {
				throw JsonError("ROR JSON array element must be an object");
			}
			out.push_back(ParseRorOrgObject(item));
		}
	} else if (root.IsObject()) {
		out.push_back(ParseRorOrgObject(root));
	} else {
		throw JsonError("ROR JSON root must be an object or array of objects");
	}
}

} // namespace viaf
