#include "viaf/id.hpp"

#include <cctype>
#include <cstdint>

namespace viaf {

namespace {

std::string_view Trim(std::string_view s) {
	while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n')) {
		s.remove_prefix(1);
	}
	while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) {
		s.remove_suffix(1);
	}
	return s;
}

bool StartsWithAsciiCI(std::string_view s, std::string_view prefix) {
	if (s.size() < prefix.size()) {
		return false;
	}
	for (size_t i = 0; i < prefix.size(); i++) {
		unsigned char a = static_cast<unsigned char>(s[i]);
		unsigned char b = static_cast<unsigned char>(prefix[i]);
		if (std::tolower(a) != std::tolower(b)) {
			return false;
		}
	}
	return true;
}

void AppendAsciiFoldedLatin(uint32_t cp, std::string &out) {
	// Common Latin-1 Supplement (U+00C0..U+00FF) and Latin Extended-A/B folds
	// for NACO-inspired cross-catalog match keys (covers French, German,
	// Spanish, Portuguese, Italian, Nordic, Polish, Czech, Turkish, etc.).
	switch (cp) {
	case 0x00C0:
	case 0x00C1:
	case 0x00C2:
	case 0x00C3:
	case 0x00C4:
	case 0x00C5:
	case 0x00E0:
	case 0x00E1:
	case 0x00E2:
	case 0x00E3:
	case 0x00E4:
	case 0x00E5:
	case 0x0100:
	case 0x0101:
	case 0x0102:
	case 0x0103:
	case 0x0104:
	case 0x0105:
		out.push_back('a');
		return;
	case 0x00C6:
	case 0x00E6:
		out.append("ae");
		return;
	case 0x00C7:
	case 0x00E7:
	case 0x0106:
	case 0x0107:
	case 0x010C:
	case 0x010D:
		out.push_back('c');
		return;
	case 0x010E:
	case 0x010F:
	case 0x0110:
	case 0x0111:
	case 0x00D0:
	case 0x00F0:
		out.push_back('d');
		return;
	case 0x00C8:
	case 0x00C9:
	case 0x00CA:
	case 0x00CB:
	case 0x00E8:
	case 0x00E9:
	case 0x00EA:
	case 0x00EB:
	case 0x0112:
	case 0x0113:
	case 0x0118:
	case 0x0119:
	case 0x011A:
	case 0x011B:
		out.push_back('e');
		return;
	case 0x011E:
	case 0x011F:
		out.push_back('g');
		return;
	case 0x00CC:
	case 0x00CD:
	case 0x00CE:
	case 0x00CF:
	case 0x00EC:
	case 0x00ED:
	case 0x00EE:
	case 0x00EF:
	case 0x012A:
	case 0x012B:
	case 0x0130:
	case 0x0131:
		out.push_back('i');
		return;
	case 0x0141:
	case 0x0142:
		out.push_back('l');
		return;
	case 0x00D1:
	case 0x00F1:
	case 0x0143:
	case 0x0144:
	case 0x0147:
	case 0x0148:
		out.push_back('n');
		return;
	case 0x00D2:
	case 0x00D3:
	case 0x00D4:
	case 0x00D5:
	case 0x00D6:
	case 0x00D8:
	case 0x00F2:
	case 0x00F3:
	case 0x00F4:
	case 0x00F5:
	case 0x00F6:
	case 0x00F8:
	case 0x014C:
	case 0x014D:
	case 0x0150:
	case 0x0151:
		out.push_back('o');
		return;
	case 0x0152:
	case 0x0153:
		out.append("oe");
		return;
	case 0x0158:
	case 0x0159:
		out.push_back('r');
		return;
	case 0x015A:
	case 0x015B:
	case 0x015E:
	case 0x015F:
	case 0x0160:
	case 0x0161:
		out.push_back('s');
		return;
	case 0x00DF:
		out.append("ss");
		return;
	case 0x0162:
	case 0x0163:
	case 0x0164:
	case 0x0165:
		out.push_back('t');
		return;
	case 0x00D9:
	case 0x00DA:
	case 0x00DB:
	case 0x00DC:
	case 0x00F9:
	case 0x00FA:
	case 0x00FB:
	case 0x00FC:
	case 0x016A:
	case 0x016B:
	case 0x016E:
	case 0x016F:
	case 0x0170:
	case 0x0171:
		out.push_back('u');
		return;
	case 0x00DD:
	case 0x00FD:
	case 0x00FF:
		out.push_back('y');
		return;
	case 0x0179:
	case 0x017A:
	case 0x017B:
	case 0x017C:
	case 0x017D:
	case 0x017E:
		out.push_back('z');
		return;
	case 0x00DE:
	case 0x00FE:
		out.append("th");
		return;
	default:
		break;
	}
	// Combining diacritical marks (U+0300..U+036F): drop for matching.
	if (cp >= 0x0300 && cp <= 0x036F) {
		return;
	}
	// Punctuation-like Unicode codepoints -> space separator.
	if (cp == 0x00A0 || (cp >= 0x2000 && cp <= 0x206F)) {
		out.push_back(' ');
		return;
	}
	// Re-encode non-Latin scripts (Cyrillic, Greek, CJK, Arabic, Hebrew, etc.) verbatim.
	if (cp < 0x80) {
		out.push_back(static_cast<char>(cp));
	} else if (cp < 0x800) {
		out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
		out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
	} else if (cp < 0x10000) {
		out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
		out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
		out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
	} else if (cp <= 0x10FFFF) {
		out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
		out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
		out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
		out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
	}
}

uint32_t DecodeUtf8(std::string_view s, size_t &i) {
	unsigned char b0 = static_cast<unsigned char>(s[i]);
	if (b0 < 0x80) {
		i += 1;
		return b0;
	}
	if ((b0 & 0xE0) == 0xC0 && i + 1 < s.size()) {
		unsigned char b1 = static_cast<unsigned char>(s[i + 1]);
		if ((b1 & 0xC0) == 0x80) {
			i += 2;
			return (static_cast<uint32_t>(b0 & 0x1F) << 6) | static_cast<uint32_t>(b1 & 0x3F);
		}
	}
	if ((b0 & 0xF0) == 0xE0 && i + 2 < s.size()) {
		unsigned char b1 = static_cast<unsigned char>(s[i + 1]);
		unsigned char b2 = static_cast<unsigned char>(s[i + 2]);
		if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80) {
			i += 3;
			return (static_cast<uint32_t>(b0 & 0x0F) << 12) | (static_cast<uint32_t>(b1 & 0x3F) << 6) |
			       static_cast<uint32_t>(b2 & 0x3F);
		}
	}
	if ((b0 & 0xF8) == 0xF0 && i + 3 < s.size()) {
		unsigned char b1 = static_cast<unsigned char>(s[i + 1]);
		unsigned char b2 = static_cast<unsigned char>(s[i + 2]);
		unsigned char b3 = static_cast<unsigned char>(s[i + 3]);
		if ((b1 & 0xC0) == 0x80 && (b2 & 0xC0) == 0x80 && (b3 & 0xC0) == 0x80) {
			i += 4;
			return (static_cast<uint32_t>(b0 & 0x07) << 18) | (static_cast<uint32_t>(b1 & 0x3F) << 12) |
			       (static_cast<uint32_t>(b2 & 0x3F) << 6) | static_cast<uint32_t>(b3 & 0x3F);
		}
	}
	i += 1;
	return b0;
}

} // namespace

bool NormalizeId(std::string_view input, std::string &out) {
	std::string_view s = Trim(input);
	if (s.empty()) {
		return false;
	}
	static constexpr std::string_view PREFIXES[] = {
	    "https://viaf.org/viaf/",
	    "http://viaf.org/viaf/",
	    "https://www.viaf.org/viaf/",
	    "http://www.viaf.org/viaf/",
	    "viaf:",
	};
	for (auto prefix : PREFIXES) {
		if (StartsWithAsciiCI(s, prefix)) {
			s.remove_prefix(prefix.size());
			break;
		}
	}
	// Strip optional fragment (#...), query (?...), or known trailing representation suffix.
	const size_t hash_pos = s.find('#');
	if (hash_pos != std::string_view::npos) {
		s = s.substr(0, hash_pos);
	}
	const size_t q_pos = s.find('?');
	if (q_pos != std::string_view::npos) {
		s = s.substr(0, q_pos);
	}
	if (!s.empty() && s.back() == '/') {
		s.remove_suffix(1);
	}
	static constexpr std::string_view SUFFIXES[] = {
	    "/viaf.xml", "/rdf.xml", "/marc21.xml", "/justlinks.json", "/viaf.jsonld", "/viaf.json",
	};
	for (auto suffix : SUFFIXES) {
		if (s.size() > suffix.size() && StartsWithAsciiCI(s.substr(s.size() - suffix.size()), suffix)) {
			s.remove_suffix(suffix.size());
			break;
		}
	}
	if (s.empty() || s.size() > 22 || s.front() == '0') {
		return false;
	}
	for (char c : s) {
		if (c < '0' || c > '9') {
			return false;
		}
	}
	out.assign(s.data(), s.size());
	return true;
}

bool IsValidId(std::string_view input) {
	std::string canonical;
	return NormalizeId(input, canonical);
}

bool ToUri(std::string_view input, std::string &out) {
	std::string id;
	if (!NormalizeId(input, id)) {
		return false;
	}
	out = "https://viaf.org/viaf/" + id;
	return true;
}

std::string MatchKey(std::string_view input) {
	std::string folded;
	folded.reserve(input.size());
	size_t i = 0;
	while (i < input.size()) {
		unsigned char b = static_cast<unsigned char>(input[i]);
		if (b < 0x80) {
			i += 1;
			if (std::isalnum(b)) {
				folded.push_back(static_cast<char>(std::tolower(b)));
			} else if (b == '\'' || b == '`') {
				// Fold apostrophes out (O'Brien == OBrien) matching NACO practice.
				continue;
			} else {
				folded.push_back(' ');
			}
		} else {
			uint32_t cp = DecodeUtf8(input, i);
			AppendAsciiFoldedLatin(cp, folded);
		}
	}
	// Collapse runs of spaces and trim ends.
	std::string out;
	out.reserve(folded.size());
	bool need_space = false;
	for (char c : folded) {
		if (c == ' ') {
			if (!out.empty()) {
				need_space = true;
			}
		} else {
			if (need_space) {
				out.push_back(' ');
				need_space = false;
			}
			out.push_back(c);
		}
	}
	return out;
}

} // namespace viaf
