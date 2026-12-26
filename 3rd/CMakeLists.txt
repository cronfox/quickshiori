# QuickJS 0.19 still requests pre-CMP0077 option() behavior. Scope its
# shared-library choice here rather than mutating the parent's cache.
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)
set(BUILD_SHARED_LIBS ON)
set(QJS_ENABLE_INSTALL OFF)
set(QJS_BUILD_EXAMPLES OFF)
set(QJS_BUILD_LIBC OFF)
add_subdirectory(quickjs EXCLUDE_FROM_ALL)
get_target_property(qjs_type qjs TYPE)
if(NOT qjs_type STREQUAL "SHARED_LIBRARY" OR NOT TARGET qjs-libc)
    message(FATAL_ERROR "QuickShiori requires shared qjs and separate static qjs-libc; check QuickJS environment overrides")
endif()
set_target_properties(qjs-libc PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(WIN32)
    # MinGW otherwise produces libqjs.dll instead of the MSVC package name.
    set_target_properties(qjs PROPERTIES PREFIX "")
endif()

# FetchContent honors the first declaration. Keep the wrapper's feature
# detection, but pin the official SQLite 3.55.0 amalgamation instead of 3.51.3.
include(FetchContent)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()
FetchContent_Declare(sqlite3_ext
    URL https://www.sqlite.org/2026/sqlite-amalgamation-3550000.zip
    URL_HASH SHA3_256=d1ae05ff834bde94ce8d795034d3727ea12fae09711b96703539ba580b824214
)
set(sqlite3_BUILD_SHARED_LIBS OFF)
set(sqlite3_ENABLE_THREADSAFE ON)
add_subdirectory(sqlite3-cmake EXCLUDE_FROM_ALL)
set_target_properties(SQLite3 PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)

# Only patch a private build-tree copy. Normalize both inputs on Windows and
# prevent Git from discovering the outer repository when building in-tree.
find_package(Git REQUIRED)
set(binding_dir "${CMAKE_CURRENT_BINARY_DIR}/binding")
configure_file(qjs-ng-sqlite3/sqlite3.c binding/upstream.c @ONLY NEWLINE_STYLE UNIX)
configure_file(qjs-ng-sqlite3.patch binding/sqlite3.patch @ONLY NEWLINE_STYLE UNIX)
add_custom_command(OUTPUT "${binding_dir}/sqlite3.c"
    COMMAND "${CMAKE_COMMAND}" -E copy upstream.c patched.c
    COMMAND "${CMAKE_COMMAND}" -E env "GIT_CEILING_DIRECTORIES=${CMAKE_CURRENT_BINARY_DIR}"
            "${GIT_EXECUTABLE}" apply sqlite3.patch
    COMMAND "${CMAKE_COMMAND}" -E rename patched.c sqlite3.c
    DEPENDS "${binding_dir}/upstream.c" "${binding_dir}/sqlite3.patch"
    WORKING_DIRECTORY "${binding_dir}"
    VERBATIM
)
add_library(quickjs_sqlite3 MODULE "${binding_dir}/sqlite3.c")
set_target_properties(quickjs_sqlite3 PROPERTIES PREFIX "" C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_compile_definitions(quickjs_sqlite3 PRIVATE JS_SHARED_LIBRARY QUICKJS_NG_MODULE_BUILD)
target_link_libraries(quickjs_sqlite3 PRIVATE SQLite::SQLite3 qjs)
if(UNIX)
    # The wrapper probes unprefixed feature names for these dependencies.
    find_package(Threads REQUIRED)
    target_link_libraries(quickjs_sqlite3 PRIVATE Threads::Threads ${CMAKE_DL_LIBS} m)
endif()
if(MSVC)
    target_compile_options(quickjs_sqlite3 PRIVATE /utf-8)
endif()
