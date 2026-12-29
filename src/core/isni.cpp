#include "viaf/isni.hpp"

#include "viaf/id.hpp"
#include "viaf/xml.hpp"

#include <cstring>

namespace viaf {

namespace {

char AsciiLower(char c) {
	return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

char AsciiUpper(char c) {
	return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c;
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

bool HasAncestor(const std::vector<std::string> &stack, const char *name) {
	for (const auto &f : stack) {
		if (f == name) {
			return true;
		}
	}
	return false;
}

std::string TrimStr(std::string_view s) {
	s = TrimWs(s);
	return std::string(s.data(), s.size());
}

void FinalizeIsni(ParsedIsniRecord &rec) {
	rec.record.name_count = static_cast<int64_t>(rec.names.size());
	rec.record.source_count = static_cast<int64_t>(rec.sources.size());
	rec.record.creation_count = static_cast<int64_t>(rec.creations.size());
	if (rec.record.status.empty()) {
		rec.record.status = rec.record.merged_to.empty() ? "assigned" : "merged";
	}
}

} // namespace

bool NormalizeIsni(std::string_view input, std::string &out) {
	out.clear();
	std::string_view s = TrimWs(input);
	static constexpr std::string_view PREFIXES[] = {
	    "https://www.isni.org/isni/", "http://www.isni.org/isni/", "https://isni.org/isni/",
	    "http://isni.org/isni/",      "https://www.isni.org/",     "http://www.isni.org/",
	    "https://isni.org/",          "http://isni.org/",          "isni:",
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
	std::string compact;
	compact.reserve(16);
	for (char c : s) {
		if (c == ' ' || c == '-') {
			continue;
		}
		compact.push_back(AsciiUpper(c));
	}
	if (compact.size() != 16) {
		return false;
	}
	int total = 0;
	for (size_t i = 0; i < 15; i++) {
		const char c = compact[i];
		if (c < '0' || c > '9') {
			return false;
		}
		total = (total + (c - '0')) * 2;
	}
	const int rem = total % 11;
	const int res = (12 - rem) % 11;
	const char expected = (res == 10) ? 'X' : static_cast<char>('0' + res);
	if (compact[15] != expected) {
		return false;
	}
	out = std::move(compact);
	return true;
}

bool IsValidIsni(std::string_view input) {
	std::string tmp;
	return NormalizeIsni(input, tmp);
}

bool CanonicalIsniUri(std::string_view input, std::string &out) {
	std::string norm;
	if (!NormalizeIsni(input, norm)) {
		out.clear();
		return false;
	}
	out = "https://isni.org/isni/" + norm;
	return true;
}

void ParseIsniRecordsXml(const char *data, size_t len, std::vector<ParsedIsniRecord> &out) {
	XmlReader reader(data, len);
	XmlEvent ev;
	std::vector<std::string> stack;
	std::string cur_text;

	bool in_record = false;
	bool in_name = false;
	bool in_source = false;
	bool in_ext = false;
	bool in_creation = false;
	bool is_merged = false;

	ParsedIsniRecord current;
	std::string surname;
	std::string forename;
	std::string main_name;
	std::string name_use;
	std::string name_script;
	IsniSourceRow cur_source;
	IsniCreationRow cur_creation;

	const auto flush_name = [&]() {
		std::string full;
		if (!main_name.empty()) {
			full = main_name;
		} else if (!surname.empty() && !forename.empty()) {
			full = surname + ", " + forename;
		} else if (!surname.empty()) {
			full = surname;
		} else {
			full = forename;
		}
		if (!full.empty()) {
			IsniNameRow nr;
			nr.isni = current.record.isni;
			nr.name = full;
			nr.name_type = current.record.entity_type.empty() ? "unknown" : current.record.entity_type;
			nr.is_preferred = (name_use == "public");
			nr.script = name_script;
			nr.match_key = MatchKey(full);
			current.names.push_back(std::move(nr));
		}
		surname.clear();
		forename.clear();
		main_name.clear();
		name_use.clear();
		name_script.clear();
	};

	while ((ev = reader.Next()) != XmlEvent::End) {
		if (ev == XmlEvent::StartElement) {
			const char *local = reader.LocalName();
			stack.emplace_back(local);
			cur_text.clear();

			if (!in_record && (std::strcmp(local, "ISNIAssigned") == 0 || std::strcmp(local, "ISNIUnassigned") == 0)) {
				in_record = true;
				current = ParsedIsniRecord {};
				current.record.status = (std::strcmp(local, "ISNIUnassigned") == 0) ? "unassigned" : "assigned";
				is_merged = false;
			} else if (in_record) {
				if (std::strcmp(local, "personOrFiction") == 0) {
					current.record.entity_type = "person";
				} else if (std::strcmp(local, "organisation") == 0) {
					current.record.entity_type = "organisation";
				} else if (std::strcmp(local, "personalName") == 0 || std::strcmp(local, "organisationName") == 0) {
					in_name = true;
					surname.clear();
					forename.clear();
					main_name.clear();
					name_use.clear();
					name_script.clear();
				} else if (std::strcmp(local, "sources") == 0) {
					in_source = true;
					cur_source = IsniSourceRow {};
				} else if (std::strcmp(local, "externalInformation") == 0) {
					in_ext = true;
					cur_source = IsniSourceRow {};
				} else if (std::strcmp(local, "titleOfWork") == 0) {
					in_creation = true;
					cur_creation = IsniCreationRow {};
				} else if (std::strcmp(local, "merged") == 0) {
					is_merged = true;
				}
			}
		} else if (ev == XmlEvent::Text && in_record) {
			cur_text.append(reader.Text());
		} else if (ev == XmlEvent::EndElement) {
			const char *local = reader.LocalName();
			const std::string val = TrimStr(cur_text);

			if (in_record) {
				if (std::strcmp(local, "isniUnformatted") == 0 || std::strcmp(local, "isni") == 0) {
					if (!val.empty()) {
						std::string norm;
						if (!NormalizeIsni(val, norm)) {
							norm = val;
						}
						if (is_merged) {
							current.record.merged_to = norm;
							current.record.status = "merged";
						} else if (current.record.isni.empty()) {
							current.record.isni = norm;
						}
					}
				} else if (in_name) {
					if (std::strcmp(local, "surname") == 0 && !val.empty()) {
						surname = val;
					} else if (std::strcmp(local, "forename") == 0 && !val.empty()) {
						forename = val;
					} else if (std::strcmp(local, "mainName") == 0 && !val.empty()) {
						main_name = val;
					} else if (std::strcmp(local, "nameUse") == 0 && !val.empty()) {
						name_use = val;
					} else if (std::strcmp(local, "script") == 0 && !val.empty()) {
						name_script = val;
					} else if (std::strcmp(local, "personalName") == 0 || std::strcmp(local, "organisationName") == 0) {
						flush_name();
						in_name = false;
					}
				} else if (in_source) {
					if (std::strcmp(local, "codeOfSource") == 0 && !val.empty()) {
						cur_source.source_code = val;
					} else if (std::strcmp(local, "sourceIdentifier") == 0 && !val.empty()) {
						cur_source.local_id = val;
					} else if (std::strcmp(local, "sources") == 0) {
						if (!cur_source.source_code.empty() || !cur_source.local_id.empty()) {
							cur_source.isni = current.record.isni;
							current.sources.push_back(std::move(cur_source));
						}
						in_source = false;
					}
				} else if (in_ext) {
					if (std::strcmp(local, "information") == 0 && !val.empty()) {
						cur_source.source_code = val;
					} else if (std::strcmp(local, "URI") == 0 && !val.empty()) {
						cur_source.uri = val;
					} else if (std::strcmp(local, "externalInformation") == 0) {
						if (!cur_source.uri.empty() || !cur_source.source_code.empty()) {
							cur_source.isni = current.record.isni;
							if (cur_source.source_code.empty()) {
								cur_source.source_code = "EXT";
							}
							current.sources.push_back(std::move(cur_source));
						}
						in_ext = false;
					}
				} else if (in_creation) {
					if (std::strcmp(local, "title") == 0 && !val.empty()) {
						cur_creation.title = val;
					} else if (std::strcmp(local, "role") == 0 && !val.empty()) {
						cur_creation.role = val;
					} else if (std::strcmp(local, "medium") == 0 && !val.empty()) {
						cur_creation.medium = val;
					} else if (std::strcmp(local, "titleOfWork") == 0) {
						if (!cur_creation.title.empty()) {
							cur_creation.isni = current.record.isni;
							current.creations.push_back(std::move(cur_creation));
						}
						in_creation = false;
					}
				} else if ((std::strcmp(local, "birthDate") == 0 || std::strcmp(local, "datesOfBirth") == 0) &&
				           !val.empty() && current.record.birth_date.empty()) {
					current.record.birth_date = val;
				} else if ((std::strcmp(local, "deathDate") == 0 || std::strcmp(local, "datesOfDeath") == 0) &&
				           !val.empty() && current.record.death_date.empty()) {
					current.record.death_date = val;
				} else if (std::strcmp(local, "nationality") == 0 && !val.empty() && !HasAncestor(stack, "sources")) {
					if (!current.record.nationality.empty()) {
						current.record.nationality.append("; ");
					}
					current.record.nationality.append(val);
				} else if (std::strcmp(local, "merged") == 0) {
					is_merged = false;
				} else if (std::strcmp(local, "ISNIAssigned") == 0 || std::strcmp(local, "ISNIUnassigned") == 0) {
					// Backfill record ISNI onto child rows if <isniUnformatted> appeared later.
					for (auto &n : current.names) {
						if (n.isni.empty()) {
							n.isni = current.record.isni;
						}
					}
					for (auto &s : current.sources) {
						if (s.isni.empty()) {
							s.isni = current.record.isni;
						}
					}
					for (auto &c : current.creations) {
						if (c.isni.empty()) {
							c.isni = current.record.isni;
						}
					}
					FinalizeIsni(current);
					out.push_back(std::move(current));
					in_record = false;
				}
			}

			if (!stack.empty()) {
				stack.pop_back();
			}
			cur_text.clear();
		}
	}
}

} // namespace viaf
