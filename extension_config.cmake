# Extension config for building `viaf` in-tree with DuckDB.
duckdb_extension_load(core_functions)

duckdb_extension_load(viaf
    SOURCE_DIR ${CMAKE_CURRENT_LIST_DIR}
    LOAD_TESTS
)

# DuckDB v2.0 links only extensions listed here (or in STATICALLY_LINK_EXTENSIONS).
if(COMMAND duckdb_extension_statically_link)
    duckdb_extension_statically_link(viaf)
endif()
