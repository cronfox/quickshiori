# Both runtime entry points own a separate registry, but compile the same ABI,
# session, resolver and logging code. quickjs-libc is linked statically, qjs is not.
add_library(quickshiori_runtime OBJECT
    quickshiori.cpp
    runtime.cpp
    modules.cpp
    quickshiori_log.cpp
    quickshiori_module.cpp)
target_include_directories(quickshiori_runtime PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_definitions(quickshiori_runtime PUBLIC QUICKJS_NG_BUILD PRIVATE QUICKSHIORI_BUILD)
target_link_libraries(quickshiori_runtime PUBLIC qjs-libc qjs ${CMAKE_DL_LIBS})
set_target_properties(quickshiori_runtime PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)

add_library(quickshiori SHARED entry.cpp)
target_link_libraries(quickshiori PRIVATE quickshiori_runtime)
if(WIN32)
    set_target_properties(quickshiori PROPERTIES PREFIX "")
else()
    # Also hide symbols pulled from archives and C++ template instantiations.
    set(exports "${CMAKE_CURRENT_SOURCE_DIR}/exports.map")
    target_link_options(quickshiori PRIVATE "LINKER:--version-script=${exports}")
    set_property(TARGET quickshiori APPEND PROPERTY LINK_DEPENDS "${exports}")
endif()
