#include "viaf/xml.hpp"

#include <cstdint>
#include <cstring>

namespace viaf {

namespace {

inline bool IsXmlSpace(char c) {
	return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

inline void AppendUtf8(uint32_t cp, std::string &out) {
	if (cp == 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
		throw XmlError("invalid numeric character reference");
	}
	if (cp < 0x80) {
		out.push_back(static_cast<char>(cp));
	} else if (cp < 0x800) {
		out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
		out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
	} else if (cp < 0x10000) {
		out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
		out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
		out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
	} else {
		out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
		out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
		out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
		out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
	}
}

bool MatchEntity(const char *ent, size_t len, std::string &out) {
	if (len == 3 && std::memcmp(ent, "amp", 3) == 0) {
		out.push_back('&');
		return true;
	}
	if (len == 2 && std::memcmp(ent, "lt", 2) == 0) {
		out.push_back('<');
		return true;
	}
	if (len == 2 && std::memcmp(ent, "gt", 2) == 0) {
		out.push_back('>');
		return true;
	}
	if (len == 4 && std::memcmp(ent, "quot", 4) == 0) {
		out.push_back('"');
		return true;
	}
	if (len == 4 && std::memcmp(ent, "apos", 4) == 0) {
		out.push_back('\'');
		return true;
	}
	if (len >= 2 && ent[0] == '#') {
		uint32_t cp = 0;
		if (ent[1] == 'x' || ent[1] == 'X') {
			if (len == 2) {
				return false;
			}
			for (size_t i = 2; i < len; i++) {
				char c = ent[i];
				uint32_t d = 0;
				if (c >= '0' && c <= '9') {
					d = static_cast<uint32_t>(c - '0');
				} else if (c >= 'a' && c <= 'f') {
					d = static_cast<uint32_t>(c - 'a' + 10);
				} else if (c >= 'A' && c <= 'F') {
					d = static_cast<uint32_t>(c - 'A' + 10);
				} else {
					return false;
				}
				if (cp > 0x10FFFF / 16) {
					return false;
				}
				cp = (cp << 4) | d;
			}
		} else {
			for (size_t i = 1; i < len; i++) {
				char c = ent[i];
				if (c < '0' || c > '9') {
					return false;
				}
				if (cp > 0x10FFFF) {
					return false;
				}
				cp = cp * 10 + static_cast<uint32_t>(c - '0');
			}
		}
		AppendUtf8(cp, out);
		return true;
	}
	return false;
}

} // namespace

const char *XmlReader::LocalName() const {
	const size_t colon = name_.find(':');
	if (colon == std::string::npos) {
		return name_.c_str();
	}
	return name_.c_str() + colon + 1;
}

bool XmlReader::Attribute(const char *qname, std::string &out) const {
	for (const auto &kv : attrs_) {
		if (kv.first == qname) {
			out = kv.second;
			return true;
		}
	}
	return false;
}

void XmlReader::DecodeInto(const char *begin, const char *end, std::string &out) {
	const char *p = begin;
	while (p < end) {
		const char *amp = static_cast<const char *>(std::memchr(p, '&', static_cast<size_t>(end - p)));
		if (!amp) {
			out.append(p, static_cast<size_t>(end - p));
			break;
		}
		out.append(p, static_cast<size_t>(amp - p));
		const char *semi = static_cast<const char *>(std::memchr(amp + 1, ';', static_cast<size_t>(end - (amp + 1))));
		if (!semi) {
			throw XmlError("unterminated entity reference");
		}
		if (!MatchEntity(amp + 1, static_cast<size_t>(semi - (amp + 1)), out)) {
			throw XmlError("unsupported entity reference");
		}
		p = semi + 1;
	}
}

void XmlReader::SkipPast(const char *terminator) {
	const size_t tlen = std::strlen(terminator);
	while (p_ + tlen <= end_) {
		if (std::memcmp(p_, terminator, tlen) == 0) {
			p_ += tlen;
			return;
		}
		p_++;
	}
	throw XmlError("unterminated markup construct");
}

void XmlReader::ParseTag() {
	attrs_.clear();
	while (p_ < end_ && IsXmlSpace(*p_)) {
		p_++;
	}
	const char *name_start = p_;
	while (p_ < end_ && !IsXmlSpace(*p_) && *p_ != '>' && *p_ != '/') {
		p_++;
	}
	if (p_ == name_start || p_ >= end_) {
		throw XmlError("invalid or unterminated start tag");
	}
	name_.assign(name_start, static_cast<size_t>(p_ - name_start));

	while (p_ < end_) {
		while (p_ < end_ && IsXmlSpace(*p_)) {
			p_++;
		}
		if (p_ >= end_) {
			throw XmlError("unterminated start tag");
		}
		if (*p_ == '>') {
			p_++;
			return;
		}
		if (*p_ == '/') {
			p_++;
			if (p_ >= end_ || *p_ != '>') {
				throw XmlError("expected '>' after '/' in self-closing tag");
			}
			p_++;
			pending_end_ = true;
			return;
		}
		const char *aname_start = p_;
		while (p_ < end_ && !IsXmlSpace(*p_) && *p_ != '=' && *p_ != '>' && *p_ != '/') {
			p_++;
		}
		if (p_ == aname_start) {
			throw XmlError("empty attribute name");
		}
		std::string aname(aname_start, static_cast<size_t>(p_ - aname_start));
		while (p_ < end_ && IsXmlSpace(*p_)) {
			p_++;
		}
		if (p_ >= end_ || *p_ != '=') {
			throw XmlError("expected '=' after attribute name");
		}
		p_++;
		while (p_ < end_ && IsXmlSpace(*p_)) {
			p_++;
		}
		if (p_ >= end_ || (*p_ != '"' && *p_ != '\'')) {
			throw XmlError("expected quoted attribute value");
		}
		const char quote = *p_++;
		const char *val_start = p_;
		while (p_ < end_ && *p_ != quote) {
			p_++;
		}
		if (p_ >= end_) {
			throw XmlError("unterminated attribute value");
		}
		std::string aval;
		DecodeInto(val_start, p_, aval);
		p_++;
		attrs_.emplace_back(std::move(aname), std::move(aval));
	}
	throw XmlError("unterminated start tag");
}

XmlEvent XmlReader::Next() {
	if (pending_end_) {
		pending_end_ = false;
		return XmlEvent::EndElement;
	}
	while (p_ < end_) {
		if (*p_ != '<') {
			const char *start = p_;
			const char *lt = static_cast<const char *>(std::memchr(p_, '<', static_cast<size_t>(end_ - p_)));
			p_ = lt ? lt : end_;
			text_.clear();
			DecodeInto(start, p_, text_);
			return XmlEvent::Text;
		}
		// Tag or markup construct starting with '<'.
		if (p_ + 1 >= end_) {
			throw XmlError("trailing '<' at end of input");
		}
		if (p_[1] == '/') {
			p_ += 2;
			const char *start = p_;
			while (p_ < end_ && !IsXmlSpace(*p_) && *p_ != '>') {
				p_++;
			}
			if (p_ == start) {
				throw XmlError("empty end tag");
			}
			name_.assign(start, static_cast<size_t>(p_ - start));
			while (p_ < end_ && IsXmlSpace(*p_)) {
				p_++;
			}
			if (p_ >= end_ || *p_ != '>') {
				throw XmlError("unterminated end tag");
			}
			p_++;
			return XmlEvent::EndElement;
		}
		if (p_[1] == '?') {
			p_ += 2;
			SkipPast("?>");
			continue;
		}
		if (p_[1] == '!') {
			if (p_ + 4 <= end_ && std::memcmp(p_, "<!--", 4) == 0) {
				p_ += 4;
				SkipPast("-->");
				continue;
			}
			if (p_ + 9 <= end_ && std::memcmp(p_, "<![CDATA[", 9) == 0) {
				p_ += 9;
				const char *start = p_;
				SkipPast("]]>");
				text_.assign(start, static_cast<size_t>((p_ - 3) - start));
				return XmlEvent::Text;
			}
			// Skip DOCTYPE / markup declarations (never expands custom entities).
			p_ += 2;
			int depth = 1;
			while (p_ < end_ && depth > 0) {
				if (*p_ == '<') {
					depth++;
				} else if (*p_ == '>') {
					depth--;
				}
				p_++;
			}
			if (depth != 0) {
				throw XmlError("unterminated declaration");
			}
			continue;
		}
		p_++;
		ParseTag();
		return XmlEvent::StartElement;
	}
	return XmlEvent::End;
}

} // namespace viaf
