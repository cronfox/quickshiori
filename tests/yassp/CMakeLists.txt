set(QUICKSHIORI_YASSP "" CACHE FILEPATH "Native YASSP executable for the Ghost interoperability test")
if(QUICKSHIORI_YASSP)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME yassp_interop COMMAND Python3::Interpreter
        "${CMAKE_CURRENT_SOURCE_DIR}/interop.py" "${QUICKSHIORI_YASSP}"
        $<TARGET_FILE:quickshiori> $<TARGET_FILE:qjs>)
    set_tests_properties(yassp_interop PROPERTIES TIMEOUT 20)
endif()
