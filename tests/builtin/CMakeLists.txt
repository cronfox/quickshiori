configure_file(api.js.in api/index.js @ONLY)
add_test(NAME builtin_api COMMAND host_tests --script
    "${CMAKE_CURRENT_BINARY_DIR}/api/index.js" "$<TARGET_FILE:quickshiori>")

# The native host can read the Unicode temp path even when the Windows CRT's
# narrow fopen (used by qjs:std.loadFile) is not configured for UTF-8.
add_test(NAME builtin_logging COMMAND host_tests --script-log
    "${CMAKE_CURRENT_SOURCE_DIR}/log/index.js" "$<TARGET_FILE:quickshiori>")
