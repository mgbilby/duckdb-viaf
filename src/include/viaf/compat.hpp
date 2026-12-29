#pragma once

//! Shims over the DuckDB C++ API surfaces that differ between v1.5.x and v2.0.
//! Every version conditional in the extension lives here; the binding layer is
//! written once against these helpers (mirrors mgbilby/duckdb-yorc).

#if defined(DUCKDB_MAJOR_VERSION) && DUCKDB_MAJOR_VERSION >= 2
#define VIAF_DUCKDB_V2 1
#elif __has_include("duckdb/common/multi_file/table_function_multi_file.hpp")
#define VIAF_DUCKDB_V2 1
#else
#define VIAF_DUCKDB_V2 0
#endif

#include <type_traits>

#include "duckdb/common/string_util.hpp"
#include "duckdb/common/types/vector.hpp"
#include "duckdb/common/vector_operations/unary_executor.hpp"
#include "duckdb/function/function_set.hpp"
#include "duckdb/function/scalar_function.hpp"
#include "duckdb/function/table_function.hpp"
#include "duckdb/main/client_context.hpp"
#include "duckdb/main/extension/extension_loader.hpp"

#if VIAF_DUCKDB_V2
#include "duckdb/common/multi_file/table_function_multi_file.hpp"
#include "duckdb/common/optional.hpp"
#include "duckdb/common/vector/flat_vector.hpp"
#endif

namespace duckdb {

template <class T>
struct ViafFnArg;
template <class R, class A, class B, class C, class D>
struct ViafFnArg<R (*)(A, B, C, D)> {
	using Fourth = D;
};
using ViafBindNames = std::remove_reference<ViafFnArg<table_function_bind_t>::Fourth>::type;

#if VIAF_DUCKDB_V2
inline Identifier ViafName(const string &name) {
	return Identifier(name);
}
#else
inline string ViafName(const string &name) {
	return name;
}
#endif

template <class T>
inline T *ViafFlatData(Vector &vec) {
#if VIAF_DUCKDB_V2
	return FlatVector::GetDataMutable<T>(vec);
#else
	return FlatVector::GetData<T>(vec);
#endif
}

inline void ViafSetCardinality(DataChunk &chunk, idx_t count) {
#if VIAF_DUCKDB_V2
	chunk.SetChildCardinality(count);
#else
	chunk.SetCardinality(count);
#endif
}

template <class INPUT_TYPE, class RESULT_TYPE, class FUNC>
inline void ViafUnaryWithNulls(Vector &input, Vector &result, idx_t count, FUNC fn) {
#if VIAF_DUCKDB_V2
	UnaryExecutor::Execute<INPUT_TYPE, RESULT_TYPE>(input, result, count, [&](INPUT_TYPE in) -> optional<RESULT_TYPE> {
		bool is_null = false;
		auto value = fn(in, is_null);
		if (is_null) {
			return nullopt;
		}
		return value;
	});
#else
	UnaryExecutor::ExecuteWithNulls<INPUT_TYPE, RESULT_TYPE>(
	    input, result, count, [&](INPUT_TYPE in, ValidityMask &mask, idx_t idx) -> RESULT_TYPE {
		    bool is_null = false;
		    auto value = fn(in, is_null);
		    if (is_null) {
			    mask.SetInvalid(idx);
		    }
		    return value;
	    });
#endif
}

inline void ViafAddNamedParameter(TableFunction &function, const char *name, const LogicalType &type) {
#if VIAF_DUCKDB_V2
	auto &signature = function.GetSignature();
	auto add = [&](TypedKwargs &options) {
		options.Add(name, type);
	};
	if (signature.GetTypedKwargs()) {
		signature.ExtendTypedKwargs(add);
	} else {
		signature.WithTypedKwargs("options", add);
	}
#else
	function.named_parameters[name] = type;
#endif
}

inline void ViafRegisterScalar(ExtensionLoader &loader, ScalarFunction function, bool fallible) {
#if VIAF_DUCKDB_V2
	if (fallible) {
		function.SetFallible();
	}
#else
	(void)fallible;
#endif
	loader.RegisterFunction(std::move(function));
}

inline void ViafRegisterReader(ExtensionLoader &loader, TableFunction function, const string &name,
                               const char *reader_type) {
#if VIAF_DUCKDB_V2
	function.table_scan_progress = nullptr;
	TableFunctionMultiFileSettings settings;
	settings.reader_type = reader_type;
	settings.maximum_sample_files = 1;
	loader.RegisterFunction(
	    TableFunctionMultiFileWrapper::CreateFunctionSet(std::move(function), Identifier(name), std::move(settings)));
#else
	(void)name;
	(void)reader_type;
	loader.RegisterFunction(std::move(function));
#endif
}

inline constexpr bool ViafReaderGlobsItself() {
	return !VIAF_DUCKDB_V2;
}

} // namespace duckdb
