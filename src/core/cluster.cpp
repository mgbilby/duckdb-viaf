#include "viaf/cluster.hpp"

#include "viaf/id.hpp"
#include "viaf/xml.hpp"

#include <cstring>
#include <set>

namespace viaf {

namespace {

std::string_view TrimWs(std::string_view s) {
	while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n')) {
		s.remove_prefix(1);
	}
	while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) {
		s.remove_suffix(1);
	}
	return s;
}

std::string JoinSortedUnique(const std::set<std::string> &items) {
	std::string out;
	bool first = true;
	for (const auto &item : items) {
		if (!first) {
			out.append("; ");
		}
		out.append(item);
		first = false;
	}
	return out;
}

void AppendUnique(std::vector<std::string> &vec, const std::string &val) {
	if (val.empty()) {
		return;
	}
	for (const auto &existing : vec) {
		if (existing == val) {
			return;
		}
	}
	vec.push_back(val);
}

std::string JoinVec(const std::vector<std::string> &vec) {
	std::string out;
	for (size_t i = 0; i < vec.size(); i++) {
		if (i > 0) {
			out.append("; ");
		}
		out.append(vec[i]);
	}
	return out;
}

bool HasAncestor(const std::vector<std::string> &stack, const char *name) {
	for (const auto &frame : stack) {
		if (frame == name) {
			return true;
		}
	}
	return false;
}

void SplitSourceId(std::string_view raw, std::string &source_code, std::string &local_id) {
	const size_t pipe = raw.find('|');
	if (pipe != std::string_view::npos) {
		source_code.assign(raw.substr(0, pipe));
		local_id.assign(raw.substr(pipe + 1));
		return;
	}
	// Heuristic for URL links (Wikidata, Wikipedia, ISNI, ORCID, LC, GND, BnF).
	if (raw.find("wikidata.org/") != std::string_view::npos) {
		source_code = "WKP";
		const size_t slash = raw.rfind('/');
		local_id.assign(slash == std::string_view::npos ? raw : raw.substr(slash + 1));
	} else if (raw.find("wikipedia.org/") != std::string_view::npos) {
		source_code = "WIKIPEDIA";
		const size_t slash = raw.rfind('/');
		local_id.assign(slash == std::string_view::npos ? raw : raw.substr(slash + 1));
	} else if (raw.find("isni.org/") != std::string_view::npos) {
		source_code = "ISNI";
		const size_t slash = raw.rfind('/');
		local_id.assign(slash == std::string_view::npos ? raw : raw.substr(slash + 1));
	} else if (raw.find("orcid.org/") != std::string_view::npos) {
		source_code = "ORCID";
		const size_t slash = raw.rfind('/');
		local_id.assign(slash == std::string_view::npos ? raw : raw.substr(slash + 1));
	} else if (raw.find("id.loc.gov/") != std::string_view::npos) {
		source_code = "LC";
		const size_t slash = raw.rfind('/');
		local_id.assign(slash == std::string_view::npos ? raw : raw.substr(slash + 1));
	} else if (raw.find("d-nb.info/gnd/") != std::string_view::npos) {
		source_code = "DNB";
		const size_t slash = raw.rfind('/');
		local_id.assign(slash == std::string_view::npos ? raw : raw.substr(slash + 1));
	} else if (raw.find("data.bnf.fr/") != std::string_view::npos) {
		source_code = "BNF";
		const size_t slash = raw.rfind('/');
		local_id.assign(slash == std::string_view::npos ? raw : raw.substr(slash + 1));
	} else {
		source_code = "EXT";
		local_id.assign(raw);
	}
}

void FinalizeCluster(ParsedCluster &out, const std::set<std::string> &nats, const std::set<std::string> &langs) {
	out.cluster.nationalities = JoinSortedUnique(nats);
	out.cluster.languages = JoinSortedUnique(langs);
	out.cluster.source_count = static_cast<int64_t>(out.sources.size());
	out.cluster.heading_count = static_cast<int64_t>(out.headings.size());
	out.cluster.work_count = static_cast<int64_t>(out.works.size());
	// Back-fill viaf_id into child rows if <viafID> appeared after another element.
	for (auto &h : out.headings) {
		if (h.viaf_id.empty()) {
			h.viaf_id = out.cluster.viaf_id;
		}
	}
	for (auto &s : out.sources) {
		if (s.viaf_id.empty()) {
			s.viaf_id = out.cluster.viaf_id;
		}
	}
	for (auto &w : out.works) {
		if (w.viaf_id.empty()) {
			w.viaf_id = out.cluster.viaf_id;
		}
	}
	for (auto &r : out.redirects) {
		if (r.old_viaf_id.empty()) {
			r.old_viaf_id = out.cluster.viaf_id;
		}
	}
}

} // namespace

std::string_view StripLinePrefix(std::string_view line) {
	line = TrimWs(line);
	if (line.empty()) {
		return {};
	}
	if (line.front() == '<') {
		return line;
	}
	const size_t tab = line.find('\t');
	if (tab == std::string_view::npos) {
		return {};
	}
	std::string_view payload = TrimWs(line.substr(tab + 1));
	if (payload.empty() || payload.front() != '<') {
		return {};
	}
	return payload;
}

void ParseClustersXml(const char *data, size_t len, std::vector<ParsedCluster> &out) {
	XmlReader reader(data, len);
	std::vector<std::string> stack;
	std::string cur_text;
	std::string cur_attr_nsid;

	bool in_cluster = false;
	ParsedCluster current;
	std::set<std::string> cluster_nats;
	std::set<std::string> cluster_langs;

	HeadingRow cur_heading;
	std::vector<std::string> heading_sources;
	std::vector<std::string> heading_langs;
	std::vector<std::string> heading_scripts;
	bool in_heading_data = false;

	WorkRow cur_work;
	std::vector<std::string> work_sources;
	bool in_work = false;

	SourceRow cur_source;
	bool in_source = false;

	std::string redirect_target;

	while (true) {
		XmlEvent ev = reader.Next();
		if (ev == XmlEvent::End) {
			break;
		}
		if (ev == XmlEvent::StartElement) {
			const char *local = reader.LocalName();
			stack.emplace_back(local);
			cur_text.clear();

			if (std::strcmp(local, "VIAFCluster") == 0) {
				in_cluster = true;
				current = ParsedCluster {};
				cluster_nats.clear();
				cluster_langs.clear();
				redirect_target.clear();
			} else if (in_cluster && std::strcmp(local, "data") == 0 && HasAncestor(stack, "mainHeadings")) {
				in_heading_data = true;
				cur_heading = HeadingRow {};
				cur_heading.is_main = true;
				heading_sources.clear();
				heading_langs.clear();
				heading_scripts.clear();
			} else if (in_cluster && std::strcmp(local, "work") == 0 && HasAncestor(stack, "titles")) {
				in_work = true;
				cur_work = WorkRow {};
				work_sources.clear();
			} else if (in_cluster && std::strcmp(local, "source") == 0 && HasAncestor(stack, "sources")) {
				in_source = true;
				cur_source = SourceRow {};
				cur_attr_nsid.clear();
				reader.Attribute("nsid", cur_attr_nsid);
				cur_source.nsid = cur_attr_nsid;
			}
		} else if (ev == XmlEvent::Text) {
			cur_text.append(reader.Text());
		} else if (ev == XmlEvent::EndElement) {
			const char *local = reader.LocalName();
			std::string_view val = TrimWs(cur_text);

			if (in_cluster) {
				if (std::strcmp(local, "viafID") == 0) {
					if (HasAncestor(stack, "redirect")) {
						std::string norm;
						if (NormalizeId(val, norm)) {
							redirect_target = norm;
						} else if (!val.empty()) {
							redirect_target.assign(val);
						}
					} else if (stack.size() == 2 || (stack.size() >= 2 && stack[stack.size() - 2] == "VIAFCluster")) {
						std::string norm;
						if (NormalizeId(val, norm)) {
							current.cluster.viaf_id = norm;
						} else if (!val.empty()) {
							current.cluster.viaf_id.assign(val);
						}
					}
				} else if (std::strcmp(local, "nameType") == 0 && !val.empty()) {
					if (in_heading_data) {
						cur_heading.name_type.assign(val);
					} else if (current.cluster.name_type.empty()) {
						current.cluster.name_type.assign(val);
					}
				} else if (std::strcmp(local, "birthDate") == 0 && !val.empty() && current.cluster.birth_date.empty()) {
					current.cluster.birth_date.assign(val);
				} else if (std::strcmp(local, "deathDate") == 0 && !val.empty() && current.cluster.death_date.empty()) {
					current.cluster.death_date.assign(val);
				} else if (std::strcmp(local, "dateType") == 0 && !val.empty() && current.cluster.date_type.empty()) {
					current.cluster.date_type.assign(val);
				} else if (std::strcmp(local, "title") == 0 && !val.empty() && in_work) {
					cur_work.title.assign(val);
				} else if (std::strcmp(local, "text") == 0 && !val.empty()) {
					if (in_heading_data) {
						cur_heading.heading.assign(val);
					} else if (in_work && cur_work.title.empty()) {
						cur_work.title.assign(val);
					} else if (HasAncestor(stack, "nationalityOfEntity")) {
						cluster_nats.emplace(val);
					} else if (HasAncestor(stack, "languageOfEntity")) {
						cluster_langs.emplace(val);
					}
				} else if (std::strcmp(local, "s") == 0 && !val.empty()) {
					if (in_heading_data) {
						AppendUnique(heading_sources, std::string(val));
					} else if (in_work) {
						AppendUnique(work_sources, std::string(val));
					}
				} else if (std::strcmp(local, "l") == 0 && !val.empty() && in_heading_data) {
					AppendUnique(heading_langs, std::string(val));
				} else if (std::strcmp(local, "script") == 0 && !val.empty() && in_heading_data) {
					AppendUnique(heading_scripts, std::string(val));
				} else if (std::strcmp(local, "source") == 0 && in_source) {
					if (!val.empty()) {
						cur_source.raw_id.assign(val);
						SplitSourceId(val, cur_source.source_code, cur_source.local_id);
						cur_source.viaf_id = current.cluster.viaf_id;
						current.sources.push_back(std::move(cur_source));
					}
					in_source = false;
				} else if (std::strcmp(local, "xLink") == 0 && HasAncestor(stack, "xLinks") && !val.empty()) {
					SourceRow link_src;
					link_src.viaf_id = current.cluster.viaf_id;
					link_src.raw_id.assign(val);
					SplitSourceId(val, link_src.source_code, link_src.local_id);
					current.sources.push_back(std::move(link_src));
				} else if (std::strcmp(local, "data") == 0 && in_heading_data) {
					if (!cur_heading.heading.empty()) {
						cur_heading.viaf_id = current.cluster.viaf_id;
						if (cur_heading.name_type.empty()) {
							cur_heading.name_type = current.cluster.name_type;
						}
						cur_heading.sources = JoinVec(heading_sources);
						cur_heading.languages = JoinVec(heading_langs);
						cur_heading.scripts = JoinVec(heading_scripts);
						cur_heading.match_key = MatchKey(cur_heading.heading);
						current.headings.push_back(std::move(cur_heading));
					}
					in_heading_data = false;
				} else if (std::strcmp(local, "work") == 0 && in_work) {
					if (!cur_work.title.empty()) {
						cur_work.viaf_id = current.cluster.viaf_id;
						cur_work.sources = JoinVec(work_sources);
						current.works.push_back(std::move(cur_work));
					}
					in_work = false;
				} else if (std::strcmp(local, "redirect") == 0 && !redirect_target.empty()) {
					current.cluster.redirect_to = redirect_target;
					RedirectRow rr;
					rr.old_viaf_id = current.cluster.viaf_id;
					rr.new_viaf_id = redirect_target;
					current.redirects.push_back(std::move(rr));
					redirect_target.clear();
				} else if (std::strcmp(local, "VIAFCluster") == 0) {
					FinalizeCluster(current, cluster_nats, cluster_langs);
					out.push_back(std::move(current));
					in_cluster = false;
				}
			}

			if (!stack.empty()) {
				stack.pop_back();
			}
			cur_text.clear();
		}
	}
}

void ParseClusterXml(const char *data, size_t len, ParsedCluster &out) {
	std::string_view payload = StripLinePrefix(std::string_view(data, len));
	if (payload.empty()) {
		throw XmlError("empty VIAF cluster XML");
	}
	std::vector<ParsedCluster> parsed;
	ParseClustersXml(payload.data(), payload.size(), parsed);
	if (parsed.empty()) {
		throw XmlError("no <VIAFCluster> element found");
	}
	out = std::move(parsed.front());
}

bool ParseLinkLine(std::string_view line, LinkRow &out) {
	line = TrimWs(line);
	if (line.empty() || line.front() == '#') {
		return false;
	}
	const size_t tab = line.find('\t');
	if (tab == std::string_view::npos) {
		return false;
	}
	std::string_view left = TrimWs(line.substr(0, tab));
	std::string_view right = TrimWs(line.substr(tab + 1));
	if (left.empty() || right.empty()) {
		return false;
	}
	// If there is a third column, keep only the second field as target URI/ID.
	const size_t tab2 = right.find('\t');
	if (tab2 != std::string_view::npos) {
		right = TrimWs(right.substr(0, tab2));
	}
	std::string viaf_id;
	if (!NormalizeId(left, viaf_id)) {
		return false;
	}
	out = LinkRow {};
	out.viaf_id = std::move(viaf_id);
	out.uri.assign(right.data(), right.size());
	SplitSourceId(right, out.source_code, out.local_id);
	return true;
}

} // namespace viaf
