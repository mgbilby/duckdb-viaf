# Uses the shared DuckDB extension build system (git submodules: duckdb,
# extension-ci-tools). `make release` / `make debug` / `make test` / `make core_test`.
PROJ_DIR := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))

EXT_NAME=viaf
EXT_CONFIG=${PROJ_DIR}extension_config.cmake

# DuckDB 2.0's default CLI profile emits -march=x86-64-v3 on Linux amd64,
# SIGILLing pre-Haswell CPUs (see mgbilby/duckdb-marc21); the EXTENSION profile
# pins the x86-64-v2 baseline. ?= lets CI-provided EXT_FLAGS (windows) win.
EXT_FLAGS ?= -DDUCKDB_OPTIMIZATION_PROFILE=EXTENSION

ifneq ($(wildcard extension-ci-tools/makefiles/duckdb_extension.Makefile),)
include extension-ci-tools/makefiles/duckdb_extension.Makefile
endif

# Standalone checks for src/core/ (no DuckDB required, builds in seconds).
.PHONY: core_test
core_test:
	mkdir -p build
	g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror -O2 -Isrc/include src/core/*.cpp test/cpp/core_test.cpp -o build/core_test
	./build/core_test

# Formatting fallback when submodules are not checked out.
ifeq ($(wildcard extension-ci-tools/makefiles/duckdb_extension.Makefile),)
.PHONY: format format-check
format:
	clang-format -i src/*.cpp src/include/*.hpp src/core/*.cpp src/include/viaf/*.hpp test/cpp/*.cpp

format-check:
	clang-format --dry-run --Werror src/*.cpp src/include/*.hpp src/core/*.cpp src/include/viaf/*.hpp test/cpp/*.cpp
endif

# Portability checks without building DuckDB (mirrors mgbilby/duckdb-yorc):
# src/core + core_test with -Werror under every compiler found, and (when the
# duckdb/ submodule is present) the binding TU against DuckDB headers.
STRICT = -std=c++17 -Wall -Wextra -Wpedantic -Werror -O2 -Isrc/include
EXT_STRICT = -std=c++17 -Wall -Wextra -Werror -Wno-unused-parameter -fsyntax-only \
	-isystem duckdb/src/include -isystem duckdb/third_party/fmt/include -isystem duckdb/third_party/re2 -Isrc/include
.PHONY: portability_check
portability_check:
	mkdir -p build/portability
	@set -e; run() { echo "== $$*"; "$$@"; }; \
	for cxx in g++ clang++; do \
		if command -v $$cxx >/dev/null; then \
			run $$cxx $(STRICT) src/core/*.cpp test/cpp/core_test.cpp -o build/portability/core_$$cxx; \
			./build/portability/core_$$cxx 2>/dev/null | tail -1; \
		fi; \
	done; \
	if printf '#include <cerrno>\nint main(){}\n' | g++ -m32 -x c++ - -o build/portability/m32 2>/dev/null; then \
		run g++ -m32 $(STRICT) src/core/*.cpp test/cpp/core_test.cpp -o build/portability/core_m32; \
		./build/portability/core_m32 2>/dev/null | tail -1; \
	fi; \
	if command -v aarch64-linux-gnu-g++ >/dev/null; then \
		run aarch64-linux-gnu-g++ -static $(STRICT) src/core/*.cpp test/cpp/core_test.cpp -o build/portability/core_arm64; \
		if command -v qemu-aarch64 >/dev/null; then qemu-aarch64 build/portability/core_arm64 2>/dev/null | tail -1; fi; \
	fi; \
	if command -v x86_64-w64-mingw32-g++-posix >/dev/null; then \
		run x86_64-w64-mingw32-g++-posix -static $(STRICT) src/core/*.cpp test/cpp/core_test.cpp -o build/portability/core.exe; \
	fi; \
	if [ -d duckdb/src/include ]; then \
		run g++ $(EXT_STRICT) -Wpedantic -Wno-redundant-move src/viaf_extension.cpp; \
		if command -v clang++ >/dev/null; then run clang++ $(EXT_STRICT) src/viaf_extension.cpp; fi; \
		if command -v x86_64-w64-mingw32-g++-posix >/dev/null; then run x86_64-w64-mingw32-g++-posix $(EXT_STRICT) -Wno-redundant-move src/viaf_extension.cpp; fi; \
		if command -v aarch64-linux-gnu-g++ >/dev/null; then run aarch64-linux-gnu-g++ $(EXT_STRICT) -Wno-redundant-move src/viaf_extension.cpp; fi; \
	fi; \
	echo "portability_check: ok"
