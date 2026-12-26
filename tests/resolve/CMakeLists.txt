add_test(NAME resolve_scripts COMMAND host_tests --script
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/index.js" $<TARGET_FILE:quickshiori>)
# Keep fixtures out of directories normally excluded by Git and packaging tools.
# Recreate the nested node_modules layout only in the build tree.
file(GLOB_RECURSE package_files CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}/packages"
    "${CMAKE_CURRENT_SOURCE_DIR}/packages/*")
foreach(file IN LISTS package_files)
    string(REPLACE "package-root/" "node_modules/" destination "${file}")
    configure_file("packages/${file}" "packages/${destination}" COPYONLY)
endforeach()
add_test(NAME resolve_packages COMMAND host_tests --script
    "${CMAKE_CURRENT_BINARY_DIR}/packages/index.js" $<TARGET_FILE:quickshiori>)
add_test(NAME resolve_native COMMAND host_tests --script
    "${CMAKE_CURRENT_SOURCE_DIR}/native/index.js" $<TARGET_FILE:quickshiori>
    $<TARGET_FILE:ukadll> $<TARGET_FILE:quickjs_sqlite3>)

# A process-relative fallback could otherwise go unnoticed on a developer machine.
set_tests_properties(resolve_scripts PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/cwd")

# Run the parser with the stock CLI, without the host resolver or native bridge.
configure_file("${PROJECT_SOURCE_DIR}/module/ukadll/saori.js" parser/saori.js COPYONLY)
configure_file(parser.js parser/index.js COPYONLY)
add_test(NAME saori_parser COMMAND qjs_exe -m index.js
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/parser")
