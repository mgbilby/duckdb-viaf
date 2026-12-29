cmake_minimum_required(VERSION 3.15)

set(TARGET_NAME viaf)
set(EXTENSION_NAME ${TARGET_NAME}_extension)
set(LOADABLE_EXTENSION_NAME ${TARGET_NAME}_loadable_extension)

project(${TARGET_NAME} VERSION 0.1.0)

include_directories(src/include)

set(EXTENSION_SOURCES
    src/viaf_extension.cpp
    src/core/id.cpp
    src/core/xml.cpp
    src/core/json.cpp
    src/core/cluster.cpp
    src/core/isni.cpp
    src/core/ror.cpp
    src/core/scholarly.cpp)

build_static_extension(${TARGET_NAME} ${EXTENSION_SOURCES})
build_loadable_extension(${TARGET_NAME} " " ${EXTENSION_SOURCES})

set_target_properties(${EXTENSION_NAME} ${LOADABLE_EXTENSION_NAME}
                      PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)

install(
  TARGETS ${EXTENSION_NAME}
  EXPORT "${DUCKDB_EXPORT_SET}"
  LIBRARY DESTINATION "${INSTALL_LIB_DIR}"
  ARCHIVE DESTINATION "${INSTALL_LIB_DIR}")
