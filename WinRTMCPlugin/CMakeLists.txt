# Compile with the same QuickJS build that deserializes the module at runtime.
set(bytecode "${CMAKE_CURRENT_BINARY_DIR}/entry_bytecode.c")
add_custom_command(
    OUTPUT "${bytecode}"
    COMMAND qjsc -m -M quickshiori -M winrtmc -N qjsc_entry -n entry.js
            -o "${bytecode}" "${CMAKE_CURRENT_SOURCE_DIR}/entry.js"
    DEPENDS entry.js qjsc
    VERBATIM)

add_library(winrtmc_plugin SHARED winrtmc_plugin.cpp "${bytecode}"
    "${PROJECT_SOURCE_DIR}/module/winrtmc/quickjs_winrtmc.cpp")
target_include_directories(winrtmc_plugin PRIVATE "${PROJECT_SOURCE_DIR}/module/winrtmc")
target_compile_definitions(winrtmc_plugin PRIVATE QUICKSHIORI_EMBEDDED_WINRTMC WINRT_LEAN_AND_MEAN)
target_link_libraries(winrtmc_plugin PRIVATE quickshiori_runtime winrtmc_worker)
set_target_properties(winrtmc_plugin PROPERTIES PREFIX "")
