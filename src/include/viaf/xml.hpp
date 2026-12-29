#pragma once

#include <cstddef>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace viaf {

class XmlError : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

enum class XmlEvent { StartElement, EndElement, Text, End };

//! Minimal non-validating, zero-dependency XML pull parser over an in-memory
//! buffer (follows the duckdb-yorc pattern). Handles elements, attributes,
//! text, CDATA, the five predefined XML entities, and numeric character
//! references. Comments, processing instructions, and DOCTYPE declarations are
//! skipped (no entity expansion beyond predefined/numeric refs).
//! Use LocalName() to ignore XML namespace prefixes such as `ns1:`.
class XmlReader {
public:
	XmlReader(const char *data, size_t len) : p_(data), end_(data + len) {
	}

	XmlEvent Next();

	const std::string &Name() const {
		return name_;
	}
	const char *LocalName() const;

	bool Attribute(const char *qname, std::string &out) const;

	const std::string &Text() const {
		return text_;
	}

private:
	void ParseTag();
	void SkipPast(const char *terminator);
	static void DecodeInto(const char *begin, const char *end, std::string &out);

	const char *p_;
	const char *end_;
	std::string name_;
	std::string text_;
	std::vector<std::pair<std::string, std::string>> attrs_;
	bool pending_end_ = false;
};

} // namespace viaf
