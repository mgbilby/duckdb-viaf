#include "viaf/json.hpp"

#include <cstdlib>
#include <cstring>
#include <errno.h>
#include <limits>

namespace viaf {

namespace {

constexpr int MAX_JSON_DEPTH = 64;

void AppendUtf8(std::string &out, uint32_t cp) {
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

struct Parser {
	std::string_view src;
	size_t pos = 0;

	void SkipWs() {
		while (pos < src.size()) {
			const char c = src[pos];
			if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
				pos++;
			} else {
				break;
			}
		}
	}

	uint32_t ParseHex4() {
		if (pos + 4 > src.size()) {
			throw JsonError("truncated \\u escape in JSON string");
		}
		uint32_t val = 0;
		for (int i = 0; i < 4; i++) {
			const char c = src[pos++];
			val <<= 4;
			if (c >= '0' && c <= '9') {
				val |= static_cast<uint32_t>(c - '0');
			} else if (c >= 'a' && c <= 'f') {
				val |= static_cast<uint32_t>(10 + c - 'a');
			} else if (c >= 'A' && c <= 'F') {
				val |= static_cast<uint32_t>(10 + c - 'A');
			} else {
				throw JsonError("invalid hex digit in \\u escape");
			}
		}
		return val;
	}

	std::string ParseString() {
		if (pos >= src.size() || src[pos] != '"') {
			throw JsonError("expected '\"' at start of JSON string");
		}
		pos++;
		std::string out;
		while (pos < src.size()) {
			const char c = src[pos++];
			if (c == '"') {
				return out;
			}
			if (c == '\\') {
				if (pos >= src.size()) {
					throw JsonError("unterminated escape sequence in JSON string");
				}
				const char esc = src[pos++];
				switch (esc) {
				case '"':
					out.push_back('"');
					break;
				case '\\':
					out.push_back('\\');
					break;
				case '/':
					out.push_back('/');
					break;
				case 'b':
					out.push_back('\b');
					break;
				case 'f':
					out.push_back('\f');
					break;
				case 'n':
					out.push_back('\n');
					break;
				case 'r':
					out.push_back('\r');
					break;
				case 't':
					out.push_back('\t');
					break;
				case 'u': {
					uint32_t cp = ParseHex4();
					if (cp >= 0xD800 && cp <= 0xDBFF) {
						if (pos + 2 <= src.size() && src[pos] == '\\' && src[pos + 1] == 'u') {
							pos += 2;
							const uint32_t low = ParseHex4();
							if (low >= 0xDC00 && low <= 0xDFFF) {
								cp = 0x10000u + (((cp - 0xD800u) << 10) | (low - 0xDC00u));
							} else {
								throw JsonError("invalid low surrogate in JSON string");
							}
						} else {
							throw JsonError("unpaired high surrogate in JSON string");
						}
					} else if (cp >= 0xDC00 && cp <= 0xDFFF) {
						throw JsonError("unexpected low surrogate in JSON string");
					}
					AppendUtf8(out, cp);
					break;
				}
				default:
					throw JsonError("invalid escape character in JSON string");
				}
			} else if (static_cast<unsigned char>(c) < 0x20) {
				throw JsonError("unescaped control character in JSON string");
			} else {
				out.push_back(c);
			}
		}
		throw JsonError("unterminated JSON string");
	}

	JsonValue ParseNumber() {
		const size_t start = pos;
		bool is_float = false;
		if (pos < src.size() && src[pos] == '-') {
			pos++;
		}
		if (pos >= src.size() || src[pos] < '0' || src[pos] > '9') {
			throw JsonError("invalid JSON number");
		}
		if (src[pos] == '0') {
			pos++;
		} else {
			while (pos < src.size() && src[pos] >= '0' && src[pos] <= '9') {
				pos++;
			}
		}
		if (pos < src.size() && src[pos] == '.') {
			is_float = true;
			pos++;
			if (pos >= src.size() || src[pos] < '0' || src[pos] > '9') {
				throw JsonError("invalid fractional JSON number");
			}
			while (pos < src.size() && src[pos] >= '0' && src[pos] <= '9') {
				pos++;
			}
		}
		if (pos < src.size() && (src[pos] == 'e' || src[pos] == 'E')) {
			is_float = true;
			pos++;
			if (pos < src.size() && (src[pos] == '+' || src[pos] == '-')) {
				pos++;
			}
			if (pos >= src.size() || src[pos] < '0' || src[pos] > '9') {
				throw JsonError("invalid exponent in JSON number");
			}
			while (pos < src.size() && src[pos] >= '0' && src[pos] <= '9') {
				pos++;
			}
		}
		std::string num_str(src.substr(start, pos - start));
		JsonValue v;
		v.type = JsonType::Number;
		char *end = nullptr;
		errno = 0;
		v.num_val = std::strtod(num_str.c_str(), &end);
		if (end != num_str.c_str() + num_str.size()) {
			throw JsonError("failed to parse JSON number");
		}
		if (!is_float) {
			errno = 0;
			char *iend = nullptr;
			const long long iv = std::strtoll(num_str.c_str(), &iend, 10);
			if (errno == 0 && iend == num_str.c_str() + num_str.size()) {
				v.has_int = true;
				v.int_val = static_cast<int64_t>(iv);
			}
		}
		return v;
	}

	JsonValue ParseValue(int depth) {
		if (depth > MAX_JSON_DEPTH) {
			throw JsonError("JSON nesting depth limit exceeded");
		}
		SkipWs();
		if (pos >= src.size()) {
			throw JsonError("unexpected end of JSON input");
		}
		const char c = src[pos];
		if (c == 'n') {
			if (src.substr(pos, 4) != "null") {
				throw JsonError("invalid JSON literal");
			}
			pos += 4;
			return JsonValue {};
		}
		if (c == 't') {
			if (src.substr(pos, 4) != "true") {
				throw JsonError("invalid JSON literal");
			}
			pos += 4;
			JsonValue v;
			v.type = JsonType::Bool;
			v.bool_val = true;
			return v;
		}
		if (c == 'f') {
			if (src.substr(pos, 5) != "false") {
				throw JsonError("invalid JSON literal");
			}
			pos += 5;
			JsonValue v;
			v.type = JsonType::Bool;
			v.bool_val = false;
			return v;
		}
		if (c == '"') {
			JsonValue v;
			v.type = JsonType::String;
			v.str_val = ParseString();
			return v;
		}
		if (c == '[') {
			pos++;
			JsonValue v;
			v.type = JsonType::Array;
			SkipWs();
			if (pos < src.size() && src[pos] == ']') {
				pos++;
				return v;
			}
			while (true) {
				v.arr_val.push_back(ParseValue(depth + 1));
				SkipWs();
				if (pos >= src.size()) {
					throw JsonError("unterminated JSON array");
				}
				if (src[pos] == ']') {
					pos++;
					return v;
				}
				if (src[pos] != ',') {
					throw JsonError("expected ',' or ']' in JSON array");
				}
				pos++;
			}
		}
		if (c == '{') {
			pos++;
			JsonValue v;
			v.type = JsonType::Object;
			SkipWs();
			if (pos < src.size() && src[pos] == '}') {
				pos++;
				return v;
			}
			while (true) {
				SkipWs();
				std::string key = ParseString();
				SkipWs();
				if (pos >= src.size() || src[pos] != ':') {
					throw JsonError("expected ':' after JSON object key");
				}
				pos++;
				JsonValue val = ParseValue(depth + 1);
				v.obj_val.emplace_back(std::move(key), std::move(val));
				SkipWs();
				if (pos >= src.size()) {
					throw JsonError("unterminated JSON object");
				}
				if (src[pos] == '}') {
					pos++;
					return v;
				}
				if (src[pos] != ',') {
					throw JsonError("expected ',' or '}' in JSON object");
				}
				pos++;
			}
		}
		if (c == '-' || (c >= '0' && c <= '9')) {
			return ParseNumber();
		}
		throw JsonError("unexpected character in JSON input");
	}
};

} // namespace

JsonValue ParseJson(std::string_view input) {
	if (input.size() >= 3 && static_cast<unsigned char>(input[0]) == 0xEF &&
	    static_cast<unsigned char>(input[1]) == 0xBB && static_cast<unsigned char>(input[2]) == 0xBF) {
		input.remove_prefix(3);
	}
	Parser p {input, 0};
	JsonValue out = p.ParseValue(0);
	p.SkipWs();
	if (p.pos != input.size()) {
		throw JsonError("trailing characters after JSON value");
	}
	return out;
}

} // namespace viaf
