add_test(NAME sqlite_binding COMMAND host_tests --script
    "${CMAKE_CURRENT_SOURCE_DIR}/index.js"
    "$<TARGET_FILE:quickshiori>"
    "$<TARGET_FILE:quickjs_sqlite3>")
