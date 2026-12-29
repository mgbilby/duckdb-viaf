#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace viaf {

class JsonError : public std::runtime_error {
public:
	explicit JsonError(const std::string &msg) : std::runtime_error(msg) {
	}
};

enum class JsonType {
	Null,
	Bool,
	Number,
	String,
	Array,
	Object,
};

struct JsonValue {
	JsonType type = JsonType::Null;
	bool bool_val = false;
	double num_val = 0.0;
	bool has_int = false;
	int64_t int_val = 0;
	std::string str_val;
	std::vector<JsonValue> arr_val;
	std::vector<std::pair<std::string, JsonValue>> obj_val;

	bool IsNull() const {
		return type == JsonType::Null;
	}
	bool IsBool() const {
		return type == JsonType::Bool;
	}
	bool IsNumber() const {
		return type == JsonType::Number;
	}
	bool IsString() const {
		return type == JsonType::String;
	}
	bool IsArray() const {
		return type == JsonType::Array;
	}
	bool IsObject() const {
		return type == JsonType::Object;
	}

	const JsonValue *Get(std::string_view key) const {
		if (type != JsonType::Object) {
			return nullptr;
		}
		for (const auto &kv : obj_val) {
			if (kv.first == key) {
				return &kv.second;
			}
		}
		return nullptr;
	}
};

//! Strict RFC 8259 JSON parser with nesting-depth cap. Throws JsonError on
//! malformed input or excessive nesting. Zero external dependencies.
JsonValue ParseJson(std::string_view input);

} // namespace viaf
