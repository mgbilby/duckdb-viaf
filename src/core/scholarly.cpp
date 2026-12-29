#include "viaf/scholarly.hpp"

#include "viaf/json.hpp"

#include <algorithm>
#include <cstdlib>
#include <vector>

namespace viaf {

namespace {

char AsciiLower(char c) {
	return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

char AsciiUpper(char c) {
	return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c;
}

bool IsAsciiDigit(char c) {
	return c >= '0' && c <= '9';
}

bool IsAsciiAlpha(char c) {
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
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

std::string StripOrcid(std::string_view input) {
	std::string_view s = TrimWs(input);
	static constexpr std::string_view PREFIXES[] = {
	    "https://orcid.org/", "http://orcid.org/", "https://www.orcid.org/", "http://www.orcid.org/", "orcid:",
	};
	for (std::string_view p : PREFIXES) {
		if (StartsWithIgnoreCase(s, p)) {
			s.remove_prefix(p.size());
			break;
		}
	}
	s = TrimWs(s);
	std::string out;
	out.reserve(s.size());
	for (char c : s) {
		if (IsAsciiDigit(c) || c == '-' || c == 'X' || c == 'x') {
			out.push_back(AsciiUpper(c));
		} else {
			return "";
		}
	}
	return out.size() >= 16 ? out : "";
}

std::string StripRor(std::string_view input) {
	std::string_view s = TrimWs(input);
	static constexpr std::string_view PREFIXES[] = {
	    "https://ror.org/", "http://ror.org/", "https://www.ror.org/", "http://www.ror.org/", "ror:",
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
		return "";
	}
	std::string out;
	out.reserve(9);
	for (char c : s) {
		const char lc = AsciiLower(c);
		if ((lc >= '0' && lc <= '9') || (lc >= 'a' && lc <= 'z')) {
			out.push_back(lc);
		} else {
			return "";
		}
	}
	return out;
}

void AppendUnique(std::vector<std::string> &list, const std::string &val) {
	if (val.empty()) {
		return;
	}
	for (const auto &existing : list) {
		if (existing == val) {
			return;
		}
	}
	list.push_back(val);
}

std::string JoinSemicolon(const std::vector<std::string> &list) {
	std::string out;
	for (size_t i = 0; i < list.size(); i++) {
		if (i > 0) {
			out.append("; ");
		}
		out.append(list[i]);
	}
	return out;
}

std::string GetStr(const JsonValue *obj, std::string_view key) {
	if (!obj) {
		return "";
	}
	const JsonValue *v = obj->Get(key);
	if (v && v->IsString()) {
		return v->str_val;
	}
	return "";
}

std::string GetFirstStrFromArrayOrStr(const JsonValue *obj, std::string_view key) {
	if (!obj) {
		return "";
	}
	const JsonValue *v = obj->Get(key);
	if (!v) {
		return "";
	}
	if (v->IsString()) {
		return v->str_val;
	}
	if (v->IsArray()) {
		for (const auto &el : v->arr_val) {
			if (el.IsString() && !el.str_val.empty()) {
				return el.str_val;
			}
		}
	}
	return "";
}

int64_t GetInt(const JsonValue *obj, std::string_view key, bool *has_out = nullptr) {
	if (has_out) {
		*has_out = false;
	}
	if (!obj) {
		return 0;
	}
	const JsonValue *v = obj->Get(key);
	if (!v) {
		return 0;
	}
	if (v->IsNumber() && v->has_int) {
		if (has_out) {
			*has_out = true;
		}
		return v->int_val;
	}
	if (v->IsString() && !v->str_val.empty()) {
		char *end = nullptr;
		const long long parsed = std::strtoll(v->str_val.c_str(), &end, 10);
		if (end == v->str_val.c_str() + v->str_val.size()) {
			if (has_out) {
				*has_out = true;
			}
			return static_cast<int64_t>(parsed);
		}
	}
	return 0;
}

bool GetBool(const JsonValue *obj, std::string_view key) {
	if (!obj) {
		return false;
	}
	const JsonValue *v = obj->Get(key);
	return v && v->IsBool() && v->bool_val;
}

bool ExtractDatePartsYear(const JsonValue *obj, std::string_view key, int64_t &year_out) {
	if (!obj) {
		return false;
	}
	const JsonValue *field = obj->Get(key);
	if (!field || !field->IsObject()) {
		return false;
	}
	const JsonValue *dp = field->Get("date-parts");
	if (!dp || !dp->IsArray() || dp->arr_val.empty() || !dp->arr_val[0].IsArray() || dp->arr_val[0].arr_val.empty()) {
		return false;
	}
	const JsonValue &y = dp->arr_val[0].arr_val[0];
	if (y.IsNumber() && y.has_int) {
		year_out = y.int_val;
		return true;
	}
	return false;
}

void ExtractRorFromIdValue(const JsonValue &val, std::vector<std::string> &rors, std::string &first_ror) {
	if (val.IsString()) {
		const std::string r = StripRor(val.str_val);
		if (!r.empty()) {
			AppendUnique(rors, r);
			if (first_ror.empty()) {
				first_ror = r;
			}
		}
	}
}

void ExtractCrossrefAffiliationRor(const JsonValue &aff_obj, std::vector<std::string> &rors, std::string &first_ror) {
	const JsonValue *ids = aff_obj.Get("id");
	if (!ids || !ids->IsArray()) {
		return;
	}
	for (const auto &entry : ids->arr_val) {
		if (!entry.IsObject()) {
			continue;
		}
		const std::string id_type = GetStr(&entry, "id-type");
		if (id_type == "ROR" || id_type == "ror" || id_type.empty()) {
			const JsonValue *idv = entry.Get("id");
			if (idv) {
				ExtractRorFromIdValue(*idv, rors, first_ror);
			}
		}
	}
}

std::vector<std::string> SplitCsvLine(std::string_view line) {
	std::vector<std::string> fields;
	std::string cur;
	bool in_quotes = false;
	for (size_t i = 0; i < line.size(); i++) {
		const char c = line[i];
		if (in_quotes) {
			if (c == '"') {
				if (i + 1 < line.size() && line[i + 1] == '"') {
					cur.push_back('"');
					i++;
				} else {
					in_quotes = false;
				}
			} else {
				cur.push_back(c);
			}
		} else {
			if (c == ',') {
				fields.push_back(std::move(cur));
				cur.clear();
			} else if (c == '"' && cur.empty()) {
				in_quotes = true;
			} else if (c != '\r') {
				cur.push_back(c);
			}
		}
	}
	fields.push_back(std::move(cur));
	return fields;
}

bool ParseBoolToken(std::string_view s) {
	s = TrimWs(s);
	return StartsWithIgnoreCase(s, "yes") || StartsWithIgnoreCase(s, "true") || s == "1";
}

std::string ExtractDoiFromPidList(std::string_view field) {
	size_t pos = 0;
	while (pos < field.size()) {
		while (pos < field.size() && (field[pos] == ' ' || field[pos] == '\t' || field[pos] == ';')) {
			pos++;
		}
		const size_t start = pos;
		while (pos < field.size() && field[pos] != ' ' && field[pos] != '\t' && field[pos] != ';') {
			pos++;
		}
		std::string_view tok = field.substr(start, pos - start);
		if (StartsWithIgnoreCase(tok, "doi:")) {
			std::string norm;
			if (NormalizeDoi(tok, norm)) {
				return norm;
			}
		}
	}
	return "";
}

} // namespace

bool NormalizeDoi(std::string_view input, std::string &out) {
	out.clear();
	std::string_view s = TrimWs(input);
	static constexpr std::string_view PREFIXES[] = {
	    "https://doi.org/",
	    "http://doi.org/",
	    "https://dx.doi.org/",
	    "http://dx.doi.org/",
	    "https://www.doi.org/",
	    "http://www.doi.org/",
	    "doi:",
	};
	for (std::string_view p : PREFIXES) {
		if (StartsWithIgnoreCase(s, p)) {
			s.remove_prefix(p.size());
			break;
		}
	}
	s = TrimWs(s);
	if (s.size() < 7 || s.substr(0, 3) != "10.") {
		return false;
	}
	const size_t slash = s.find('/');
	if (slash == std::string_view::npos || slash <= 3 || slash + 1 >= s.size()) {
		return false;
	}
	for (size_t i = 3; i < slash; i++) {
		if (!IsAsciiDigit(s[i]) && s[i] != '.') {
			return false;
		}
	}
	if (s[3] == '.' || s[slash - 1] == '.') {
		return false;
	}
	out.reserve(s.size());
	for (char c : s) {
		if (static_cast<unsigned char>(c) <= 0x20 || static_cast<unsigned char>(c) == 0x7F) {
			out.clear();
			return false;
		}
		out.push_back(AsciiLower(c));
	}
	return true;
}

bool IsValidDoi(std::string_view input) {
	std::string tmp;
	return NormalizeDoi(input, tmp);
}

bool CanonicalDoiUri(std::string_view input, std::string &out) {
	std::string norm;
	if (!NormalizeDoi(input, norm)) {
		out.clear();
		return false;
	}
	out = "https://doi.org/" + norm;
	return true;
}

bool IsValidOci(std::string_view input) {
	std::string_view s = TrimWs(input);
	if (StartsWithIgnoreCase(s, "oci:")) {
		s.remove_prefix(4);
	}
	const size_t dash = s.find('-');
	if (dash == std::string_view::npos || dash == 0 || dash + 1 >= s.size()) {
		return false;
	}
	for (size_t i = 0; i < dash; i++) {
		if (!IsAsciiDigit(s[i])) {
			return false;
		}
	}
	for (size_t i = dash + 1; i < s.size(); i++) {
		if (!IsAsciiDigit(s[i])) {
			return false;
		}
	}
	return true;
}

bool IsValidOmid(std::string_view input) {
	std::string_view s = TrimWs(input);
	if (StartsWithIgnoreCase(s, "omid:")) {
		s.remove_prefix(5);
	}
	const size_t slash = s.find('/');
	if (slash == std::string_view::npos || slash < 2 || slash > 3 || slash + 1 >= s.size()) {
		return false;
	}
	for (size_t i = 0; i < slash; i++) {
		if (!IsAsciiAlpha(s[i])) {
			return false;
		}
	}
	for (size_t i = slash + 1; i < s.size(); i++) {
		if (!IsAsciiDigit(s[i])) {
			return false;
		}
	}
	return true;
}

bool NormalizePmid(std::string_view input, std::string &out) {
	out.clear();
	std::string_view s = TrimWs(input);
	static constexpr std::string_view PREFIXES[] = {
	    "https://pubmed.ncbi.nlm.nih.gov/",
	    "http://pubmed.ncbi.nlm.nih.gov/",
	    "https://www.ncbi.nlm.nih.gov/pubmed/",
	    "http://www.ncbi.nlm.nih.gov/pubmed/",
	    "pubmed:",
	    "pmid:",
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
	if (s.empty() || s.size() > 12 || s[0] == '0') {
		return false;
	}
	for (char c : s) {
		if (!IsAsciiDigit(c)) {
			return false;
		}
	}
	out.assign(s.data(), s.size());
	return true;
}

bool IsValidPmid(std::string_view input) {
	std::string tmp;
	return NormalizePmid(input, tmp);
}

bool NormalizeArxiv(std::string_view input, std::string &out) {
	out.clear();
	std::string_view s = TrimWs(input);
	static constexpr std::string_view PREFIXES[] = {
	    "https://arxiv.org/abs/", "http://arxiv.org/abs/",   "https://arxiv.org/pdf/",
	    "http://arxiv.org/pdf/",  "https://arxiv.org/html/", "arxiv:",
	};
	for (std::string_view p : PREFIXES) {
		if (StartsWithIgnoreCase(s, p)) {
			s.remove_prefix(p.size());
			break;
		}
	}
	s = TrimWs(s);
	const size_t cut = s.find_first_of("?#");
	if (cut != std::string_view::npos) {
		s = s.substr(0, cut);
	}
	if (s.size() > 4 && StartsWithIgnoreCase(s.substr(s.size() - 4), ".pdf")) {
		s.remove_suffix(4);
	}
	if (s.empty()) {
		return false;
	}
	// Strip optional version suffix v<digits>.
	std::string_view core = s;
	std::string_view ver;
	const size_t vpos = core.find_last_of("vV");
	if (vpos != std::string_view::npos && vpos + 1 < core.size()) {
		bool all_digits = true;
		for (size_t i = vpos + 1; i < core.size(); i++) {
			if (!IsAsciiDigit(core[i])) {
				all_digits = false;
				break;
			}
		}
		if (all_digits) {
			ver = core.substr(vpos);
			core = core.substr(0, vpos);
		}
	}
	bool valid = false;
	// Modern form: YYMM.NNNN or YYMM.NNNNN
	const size_t dot = core.find('.');
	if (dot == 4 && (core.size() == 9 || core.size() == 10)) {
		valid = true;
		for (size_t i = 0; i < core.size(); i++) {
			if (i == 4) {
				continue;
			}
			if (!IsAsciiDigit(core[i])) {
				valid = false;
				break;
			}
		}
	}
	// Legacy form: <category>/YYMMNNN (e.g. hep-th/9901001 or math.GT/0309136)
	if (!valid) {
		const size_t slash = core.find('/');
		if (slash != std::string_view::npos && slash >= 2 && slash + 8 == core.size()) {
			valid = true;
			for (size_t i = 0; i < slash; i++) {
				const char c = core[i];
				if (!IsAsciiAlpha(c) && c != '-' && c != '.') {
					valid = false;
					break;
				}
			}
			for (size_t i = slash + 1; valid && i < core.size(); i++) {
				if (!IsAsciiDigit(core[i])) {
					valid = false;
				}
			}
		}
	}
	if (!valid) {
		return false;
	}
	out.reserve(core.size() + ver.size());
	out.append(core.data(), core.size());
	if (!ver.empty()) {
		out.push_back('v');
		out.append(ver.data() + 1, ver.size() - 1);
	}
	return true;
}

bool NormalizeIssn(std::string_view input, std::string &out) {
	out.clear();
	std::string_view s = TrimWs(input);
	if (StartsWithIgnoreCase(s, "issn:")) {
		s.remove_prefix(5);
	}
	s = TrimWs(s);
	std::string compact;
	compact.reserve(8);
	for (char c : s) {
		if (c == '-' || c == ' ') {
			continue;
		}
		compact.push_back(AsciiUpper(c));
	}
	if (compact.size() != 8) {
		return false;
	}
	int sum = 0;
	for (size_t i = 0; i < 7; i++) {
		if (!IsAsciiDigit(compact[i])) {
			return false;
		}
		sum += (compact[i] - '0') * static_cast<int>(8 - i);
	}
	const int rem = sum % 11;
	const int check = (rem == 0) ? 0 : (11 - rem);
	const char expected = (check == 10) ? 'X' : static_cast<char>('0' + check);
	if (compact[7] != expected) {
		return false;
	}
	out = compact.substr(0, 4) + "-" + compact.substr(4, 4);
	return true;
}

bool IsValidIssn(std::string_view input) {
	std::string tmp;
	return NormalizeIssn(input, tmp);
}

bool NormalizeOpenAlexId(std::string_view input, std::string &out) {
	out.clear();
	std::string_view s = TrimWs(input);
	static constexpr std::string_view PREFIXES[] = {
	    "https://openalex.org/",
	    "http://openalex.org/",
	    "https://api.openalex.org/",
	    "http://api.openalex.org/",
	    "openalex:",
	};
	for (std::string_view p : PREFIXES) {
		if (StartsWithIgnoreCase(s, p)) {
			s.remove_prefix(p.size());
			break;
		}
	}
	s = TrimWs(s);
	// Handle api.openalex.org/works/W123 paths.
	const size_t last_slash = s.rfind('/');
	if (last_slash != std::string_view::npos && last_slash + 1 < s.size()) {
		s = s.substr(last_slash + 1);
	}
	const size_t cut = s.find_first_of("?#");
	if (cut != std::string_view::npos) {
		s = s.substr(0, cut);
	}
	if (s.size() < 2 || s.size() > 20) {
		return false;
	}
	const char prefix = AsciiUpper(s[0]);
	if (prefix != 'W' && prefix != 'A' && prefix != 'S' && prefix != 'I' && prefix != 'C' && prefix != 'P' &&
	    prefix != 'F' && prefix != 'T' && prefix != 'G') {
		return false;
	}
	for (size_t i = 1; i < s.size(); i++) {
		if (!IsAsciiDigit(s[i])) {
			return false;
		}
	}
	out.reserve(s.size());
	out.push_back(prefix);
	out.append(s.data() + 1, s.size() - 1);
	return true;
}

bool IsValidOpenAlexId(std::string_view input) {
	std::string tmp;
	return NormalizeOpenAlexId(input, tmp);
}

static std::string AbstractFromJsonObj(const JsonValue *inv) {
	if (!inv || !inv->IsObject() || inv->obj_val.empty()) {
		return "";
	}
	static constexpr int64_t MAX_TOKENS = 20000;
	std::vector<std::pair<int64_t, std::string>> pairs;
	for (const auto &kv : inv->obj_val) {
		if (!kv.second.IsArray()) {
			continue;
		}
		for (const auto &pos_v : kv.second.arr_val) {
			if (pos_v.IsNumber() && pos_v.has_int && pos_v.int_val >= 0 && pos_v.int_val < MAX_TOKENS) {
				pairs.emplace_back(pos_v.int_val, kv.first);
			}
		}
	}
	if (pairs.empty()) {
		return "";
	}
	std::sort(pairs.begin(), pairs.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
	std::string out;
	for (size_t i = 0; i < pairs.size(); i++) {
		if (i > 0) {
			out.push_back(' ');
		}
		out.append(pairs[i].second);
	}
	return out;
}

std::string ReconstructOpenAlexAbstract(std::string_view inv_idx_json) {
	std::string_view s = TrimWs(inv_idx_json);
	if (s.empty() || s == "null") {
		return "";
	}
	JsonValue root = ParseJson(s);
	return AbstractFromJsonObj(&root);
}

void ParseCrossrefWorkJson(std::string_view json, ParsedCrossrefWork &out) {
	out = ParsedCrossrefWork {};
	JsonValue root = ParseJson(json);
	if (!root.IsObject()) {
		throw JsonError("expected JSON object for Crossref work");
	}
	const JsonValue *msg = root.Get("message");
	const JsonValue *w = (msg && msg->IsObject()) ? msg : &root;

	std::string norm_doi;
	const std::string raw_doi = GetStr(w, "DOI");
	out.work.doi = NormalizeDoi(raw_doi, norm_doi) ? norm_doi : raw_doi;
	out.work.title = GetFirstStrFromArrayOrStr(w, "title");
	out.work.work_type = GetStr(w, "type");
	out.work.container_title = GetFirstStrFromArrayOrStr(w, "container-title");

	std::vector<std::string> issns;
	if (const JsonValue *issn_v = w->Get("ISSN")) {
		if (issn_v->IsArray()) {
			for (const auto &el : issn_v->arr_val) {
				if (el.IsString()) {
					AppendUnique(issns, el.str_val);
				}
			}
		} else if (issn_v->IsString()) {
			AppendUnique(issns, issn_v->str_val);
		}
	}
	out.work.issn = JoinSemicolon(issns);

	int64_t year = 0;
	if (ExtractDatePartsYear(w, "issued", year) || ExtractDatePartsYear(w, "published", year) ||
	    ExtractDatePartsYear(w, "published-print", year) || ExtractDatePartsYear(w, "published-online", year) ||
	    ExtractDatePartsYear(w, "created", year)) {
		out.work.published_year = year;
		out.work.has_published_year = true;
	}

	out.work.publisher = GetStr(w, "publisher");
	out.work.reference_count = GetInt(w, "reference-count");
	out.work.is_referenced_by_count = GetInt(w, "is-referenced-by-count");

	if (const JsonValue *lic = w->Get("license"); lic && lic->IsArray() && !lic->arr_val.empty()) {
		if (lic->arr_val[0].IsObject()) {
			out.work.license_url = GetStr(&lic->arr_val[0], "URL");
		}
	}

	std::vector<std::string> orcids;
	std::vector<std::string> rors;
	if (const JsonValue *authors = w->Get("author"); authors && authors->IsArray()) {
		out.work.author_count = static_cast<int64_t>(authors->arr_val.size());
		int64_t seq = 1;
		for (const auto &a : authors->arr_val) {
			if (!a.IsObject()) {
				seq++;
				continue;
			}
			CrossrefAuthorRow row;
			row.doi = out.work.doi;
			row.seq = seq++;
			row.given = GetStr(&a, "given");
			row.family = GetStr(&a, "family");
			if (row.family.empty()) {
				row.family = GetStr(&a, "name");
			}
			row.orcid = StripOrcid(GetStr(&a, "ORCID"));
			AppendUnique(orcids, row.orcid);
			if (const JsonValue *affs = a.Get("affiliation"); affs && affs->IsArray()) {
				std::vector<std::string> aff_names;
				for (const auto &af : affs->arr_val) {
					if (!af.IsObject()) {
						continue;
					}
					const std::string name = GetStr(&af, "name");
					if (!name.empty()) {
						aff_names.push_back(name);
					}
					ExtractCrossrefAffiliationRor(af, rors, row.ror_id);
				}
				row.affiliation = JoinSemicolon(aff_names);
			}
			out.authors.push_back(std::move(row));
		}
	}
	if (const JsonValue *funders = w->Get("funder"); funders && funders->IsArray()) {
		for (const auto &f : funders->arr_val) {
			if (!f.IsObject()) {
				continue;
			}
			const JsonValue *ids = f.Get("id");
			if (!ids || !ids->IsArray()) {
				continue;
			}
			for (const auto &entry : ids->arr_val) {
				if (entry.IsObject() && GetStr(&entry, "id-type") == "ROR") {
					std::string unused;
					if (const JsonValue *idv = entry.Get("id")) {
						ExtractRorFromIdValue(*idv, rors, unused);
					}
				}
			}
		}
	}
	out.work.orcids = JoinSemicolon(orcids);
	out.work.ror_ids = JoinSemicolon(rors);
}

void ParseDataciteRecordJson(std::string_view json, ParsedDataciteRecord &out) {
	out = ParsedDataciteRecord {};
	JsonValue root = ParseJson(json);
	if (!root.IsObject()) {
		throw JsonError("expected JSON object for DataCite record");
	}
	const JsonValue *obj = &root;
	if (const JsonValue *data = root.Get("data"); data && data->IsObject()) {
		obj = data;
	}
	const JsonValue *attrs = obj->Get("attributes");
	if (!attrs || !attrs->IsObject()) {
		attrs = obj;
	}

	std::string raw_doi = GetStr(attrs, "doi");
	if (raw_doi.empty()) {
		raw_doi = GetStr(obj, "id");
	}
	std::string norm_doi;
	out.record.doi = NormalizeDoi(raw_doi, norm_doi) ? norm_doi : raw_doi;

	if (const JsonValue *titles = attrs->Get("titles"); titles && titles->IsArray() && !titles->arr_val.empty()) {
		if (titles->arr_val[0].IsObject()) {
			out.record.title = GetStr(&titles->arr_val[0], "title");
		}
	}
	if (const JsonValue *types = attrs->Get("types"); types && types->IsObject()) {
		out.record.resource_type = GetStr(types, "resourceTypeGeneral");
		if (out.record.resource_type.empty()) {
			out.record.resource_type = GetStr(types, "resourceType");
		}
	}
	bool has_year = false;
	const int64_t year = GetInt(attrs, "publicationYear", &has_year);
	if (has_year) {
		out.record.publication_year = year;
		out.record.has_publication_year = true;
	}
	if (const JsonValue *pub = attrs->Get("publisher")) {
		if (pub->IsString()) {
			out.record.publisher = pub->str_val;
		} else if (pub->IsObject()) {
			out.record.publisher = GetStr(pub, "name");
		}
	}
	out.record.state = GetStr(attrs, "state");
	out.record.url = GetStr(attrs, "url");

	std::vector<std::string> orcids;
	std::vector<std::string> rors;
	if (const JsonValue *creators = attrs->Get("creators"); creators && creators->IsArray()) {
		out.record.creator_count = static_cast<int64_t>(creators->arr_val.size());
		int64_t seq = 1;
		for (const auto &c : creators->arr_val) {
			if (!c.IsObject()) {
				seq++;
				continue;
			}
			DataciteCreatorRow row;
			row.doi = out.record.doi;
			row.seq = seq++;
			row.name = GetStr(&c, "name");
			row.name_type = GetStr(&c, "nameType");
			row.given = GetStr(&c, "givenName");
			row.family = GetStr(&c, "familyName");
			if (const JsonValue *nids = c.Get("nameIdentifiers"); nids && nids->IsArray()) {
				for (const auto &nid : nids->arr_val) {
					if (!nid.IsObject()) {
						continue;
					}
					const std::string scheme = GetStr(&nid, "nameIdentifierScheme");
					const std::string val = GetStr(&nid, "nameIdentifier");
					if (StartsWithIgnoreCase(scheme, "ORCID")) {
						const std::string o = StripOrcid(val);
						if (!o.empty()) {
							if (row.orcid.empty()) {
								row.orcid = o;
							}
							AppendUnique(orcids, o);
						}
					} else if (StartsWithIgnoreCase(scheme, "ROR")) {
						const std::string r = StripRor(val);
						if (!r.empty()) {
							if (row.ror_id.empty()) {
								row.ror_id = r;
							}
							AppendUnique(rors, r);
						}
					}
				}
			}
			if (const JsonValue *affs = c.Get("affiliation"); affs && affs->IsArray()) {
				std::vector<std::string> aff_names;
				for (const auto &af : affs->arr_val) {
					if (af.IsString()) {
						aff_names.push_back(af.str_val);
					} else if (af.IsObject()) {
						const std::string name = GetStr(&af, "name");
						if (!name.empty()) {
							aff_names.push_back(name);
						}
						const std::string scheme = GetStr(&af, "affiliationIdentifierScheme");
						const std::string aid = GetStr(&af, "affiliationIdentifier");
						if (StartsWithIgnoreCase(scheme, "ROR") || aid.find("ror.org/") != std::string::npos) {
							const std::string r = StripRor(aid);
							if (!r.empty()) {
								if (row.ror_id.empty()) {
									row.ror_id = r;
								}
								AppendUnique(rors, r);
							}
						}
					}
				}
				row.affiliation = JoinSemicolon(aff_names);
			}
			out.creators.push_back(std::move(row));
		}
	}

	std::vector<std::string> rel_dois;
	if (const JsonValue *rels = attrs->Get("relatedIdentifiers"); rels && rels->IsArray()) {
		for (const auto &ri : rels->arr_val) {
			if (!ri.IsObject()) {
				continue;
			}
			if (StartsWithIgnoreCase(GetStr(&ri, "relatedIdentifierType"), "DOI")) {
				std::string norm;
				if (NormalizeDoi(GetStr(&ri, "relatedIdentifier"), norm)) {
					AppendUnique(rel_dois, norm);
				}
			}
		}
	}
	out.record.orcids = JoinSemicolon(orcids);
	out.record.ror_ids = JoinSemicolon(rors);
	out.record.related_dois = JoinSemicolon(rel_dois);
}

void ParseS2agPaperJson(std::string_view json, S2agPaperRow &out) {
	out = S2agPaperRow {};
	JsonValue root = ParseJson(json);
	if (!root.IsObject()) {
		throw JsonError("expected JSON object for Semantic Scholar paper");
	}
	out.corpus_id = GetInt(&root, "corpusid", &out.has_corpus_id);
	if (!out.has_corpus_id) {
		out.corpus_id = GetInt(&root, "corpusId", &out.has_corpus_id);
	}
	out.paper_id = GetStr(&root, "paperId");
	if (const JsonValue *ext = root.Get("externalids"); ext && ext->IsObject()) {
		std::string norm;
		const std::string raw_doi = GetStr(ext, "DOI");
		out.doi = NormalizeDoi(raw_doi, norm) ? norm : raw_doi;
		out.pmid = GetStr(ext, "PubMed");
		out.arxiv_id = GetStr(ext, "ArXiv");
	} else if (const JsonValue *ext2 = root.Get("externalIds"); ext2 && ext2->IsObject()) {
		std::string norm;
		const std::string raw_doi = GetStr(ext2, "DOI");
		out.doi = NormalizeDoi(raw_doi, norm) ? norm : raw_doi;
		out.pmid = GetStr(ext2, "PubMed");
		out.arxiv_id = GetStr(ext2, "ArXiv");
	}
	out.title = GetStr(&root, "title");
	out.venue = GetStr(&root, "venue");
	out.year = GetInt(&root, "year", &out.has_year);
	out.citation_count = GetInt(&root, "citationcount");
	if (out.citation_count == 0) {
		out.citation_count = GetInt(&root, "citationCount");
	}
	out.reference_count = GetInt(&root, "referencecount");
	if (out.reference_count == 0) {
		out.reference_count = GetInt(&root, "referenceCount");
	}
	out.influential_citation_count = GetInt(&root, "influentialcitationcount");
	if (out.influential_citation_count == 0) {
		out.influential_citation_count = GetInt(&root, "influentialCitationCount");
	}
	out.is_open_access = GetBool(&root, "isopenaccess") || GetBool(&root, "isOpenAccess");
	if (const JsonValue *authors = root.Get("authors"); authors && authors->IsArray()) {
		out.author_count = static_cast<int64_t>(authors->arr_val.size());
	}
}

void ParseOpenAlexWorkJson(std::string_view json, OpenAlexWorkRow &out) {
	out = OpenAlexWorkRow {};
	JsonValue root = ParseJson(json);
	if (!root.IsObject()) {
		throw JsonError("expected JSON object for OpenAlex work");
	}
	std::string norm_id;
	const std::string raw_id = GetStr(&root, "id");
	out.openalex_id = NormalizeOpenAlexId(raw_id, norm_id) ? norm_id : raw_id;

	std::string norm_doi;
	const std::string raw_doi = GetStr(&root, "doi");
	out.doi = NormalizeDoi(raw_doi, norm_doi) ? norm_doi : raw_doi;
	out.title = GetStr(&root, "display_name");
	if (out.title.empty()) {
		out.title = GetStr(&root, "title");
	}
	out.work_type = GetStr(&root, "type");
	out.publication_year = GetInt(&root, "publication_year", &out.has_publication_year);
	out.cited_by_count = GetInt(&root, "cited_by_count");
	if (const JsonValue *oa = root.Get("open_access"); oa && oa->IsObject()) {
		out.is_oa = GetBool(oa, "is_oa");
	}
	std::vector<std::string> issns;
	if (const JsonValue *pl = root.Get("primary_location"); pl && pl->IsObject()) {
		if (const JsonValue *src = pl->Get("source"); src && src->IsObject()) {
			out.primary_source = GetStr(src, "display_name");
			const std::string issn_l = GetStr(src, "issn_l");
			if (!issn_l.empty()) {
				AppendUnique(issns, issn_l);
			}
			if (const JsonValue *issn_arr = src->Get("issn"); issn_arr && issn_arr->IsArray()) {
				for (const auto &el : issn_arr->arr_val) {
					if (el.IsString()) {
						AppendUnique(issns, el.str_val);
					}
				}
			}
		}
	}
	out.issn = JoinSemicolon(issns);

	std::vector<std::string> orcids;
	std::vector<std::string> rors;
	if (const JsonValue *auths = root.Get("authorships"); auths && auths->IsArray()) {
		for (const auto &au : auths->arr_val) {
			if (!au.IsObject()) {
				continue;
			}
			if (const JsonValue *author = au.Get("author"); author && author->IsObject()) {
				const std::string o = StripOrcid(GetStr(author, "orcid"));
				AppendUnique(orcids, o);
			}
			if (const JsonValue *insts = au.Get("institutions"); insts && insts->IsArray()) {
				for (const auto &inst : insts->arr_val) {
					if (!inst.IsObject()) {
						continue;
					}
					const std::string r = StripRor(GetStr(&inst, "ror"));
					AppendUnique(rors, r);
				}
			}
		}
	}
	out.orcids = JoinSemicolon(orcids);
	out.ror_ids = JoinSemicolon(rors);
	out.abstract_text = AbstractFromJsonObj(root.Get("abstract_inverted_index"));
}

bool ParseOpenCitationsCsvLine(std::string_view line, OpenCitationsEdgeRow &out) {
	out = OpenCitationsEdgeRow {};
	if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF &&
	    static_cast<unsigned char>(line[1]) == 0xBB && static_cast<unsigned char>(line[2]) == 0xBF) {
		line.remove_prefix(3);
	}
	line = TrimWs(line);
	if (line.empty() || line.front() == '#') {
		return false;
	}
	std::vector<std::string> fields = SplitCsvLine(line);
	if (fields.size() < 3) {
		return false;
	}
	if (StartsWithIgnoreCase(TrimWs(fields[0]), "oci") && StartsWithIgnoreCase(TrimWs(fields[1]), "citing")) {
		return false;
	}
	out.oci = std::string(TrimWs(fields[0]));
	out.citing = std::string(TrimWs(fields[1]));
	out.cited = std::string(TrimWs(fields[2]));
	out.citing_doi = ExtractDoiFromPidList(out.citing);
	out.cited_doi = ExtractDoiFromPidList(out.cited);
	if (fields.size() > 3) {
		out.creation = std::string(TrimWs(fields[3]));
	}
	if (fields.size() > 4) {
		out.timespan = std::string(TrimWs(fields[4]));
	}
	if (fields.size() > 5) {
		out.journal_sc = ParseBoolToken(fields[5]);
	}
	if (fields.size() > 6) {
		out.author_sc = ParseBoolToken(fields[6]);
	}
	return !out.oci.empty() || !out.citing.empty() || !out.cited.empty();
}

} // namespace viaf
