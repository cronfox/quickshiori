set(QUICKSHIORI_YAYA_LIBRARY "" CACHE FILEPATH "YAYA 600 libaya5.so for native interoperability tests")
if(QUICKSHIORI_YAYA_LIBRARY)
    if(NOT EXISTS "${QUICKSHIORI_YAYA_LIBRARY}" OR IS_DIRECTORY "${QUICKSHIORI_YAYA_LIBRARY}")
        message(FATAL_ERROR "Expected a YAYA library at ${QUICKSHIORI_YAYA_LIBRARY}")
    endif()
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    foreach(host IN ITEMS yaya quickshiori)
        add_test(NAME yaya_interop_${host}_host
            COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/interop.py"
                ${host} "${QUICKSHIORI_YAYA_LIBRARY}" $<TARGET_FILE:quickshiori>
                $<TARGET_FILE:qjs> $<TARGET_FILE:ukadll>)
        set_tests_properties(yaya_interop_${host}_host PROPERTIES TIMEOUT 30)
    endforeach()
endif()
