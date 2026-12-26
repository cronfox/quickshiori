function(uka_fixture target mode filename)
    add_library(${target} SHARED fixture.cpp)
    target_compile_definitions(${target} PRIVATE ${mode})
    target_compile_features(${target} PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(${target} PRIVATE /utf-8)
    endif()
    set_target_properties(${target} PROPERTIES
        PREFIX "" SUFFIX "" OUTPUT_NAME "${filename}"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${target}"
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${target}")
    add_dependencies(host_tests ${target})
endfunction()

uka_fixture(uka_echo ECHO uka_echo.dll)
uka_fixture(uka_legacy LEGACY uka_legacy.dll)
uka_fixture(uka_headline HEADLINE uka_headline.dll)
uka_fixture(uka_simple STATELESS uka_simple.dll)
uka_fixture(uka_invalid INVALID_MODULE uka_invalid.dll)
add_dependencies(host_tests ukadll)
add_test(NAME ukadll_bridge COMMAND host_tests --script
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/index.js" $<TARGET_FILE:quickshiori>
    $<TARGET_FILE:ukadll> "${PROJECT_SOURCE_DIR}/module/ukadll/saori.js"
    "${PROJECT_SOURCE_DIR}/module/ukadll/saori-client.js"
    $<TARGET_FILE:uka_echo> $<TARGET_FILE:uka_legacy> $<TARGET_FILE:uka_headline>
    $<TARGET_FILE:uka_simple> $<TARGET_FILE:uka_invalid>)
set_tests_properties(ukadll_bridge PROPERTIES
    WORKING_DIRECTORY "$<TARGET_FILE_DIR:uka_echo>"
    ENVIRONMENT "SAORI_FALLBACK_PATH=;SAORI_FALLBACK_ALWAYS=")

uka_fixture(uka_multi UKA_MULTI uka_multi.dll)
uka_fixture(uka_multi_legacy UKA_MULTI_LEGACY uka_multi_legacy.dll)
add_test(NAME ukadll_multi COMMAND host_tests --script
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/multi.js" $<TARGET_FILE:quickshiori>
    $<TARGET_FILE:ukadll> $<TARGET_FILE:uka_multi> $<TARGET_FILE:uka_multi_legacy>)
set_tests_properties(ukadll_multi PROPERTIES ENVIRONMENT "SAORI_FALLBACK_PATH=;SAORI_FALLBACK_ALWAYS=")

if(UNIX)
    uka_fixture(uka_adapter UKA_ADAPTER uka_adapter.so)
    target_link_libraries(uka_adapter PRIVATE uka_multi)
    set_target_properties(uka_adapter PROPERTIES BUILD_RPATH "$ORIGIN")
    add_test(NAME ukadll_adapter COMMAND host_tests --script
        "${CMAKE_CURRENT_SOURCE_DIR}/scripts/adapter.js" $<TARGET_FILE:quickshiori>
        $<TARGET_FILE:ukadll> $<TARGET_FILE:uka_adapter> $<TARGET_FILE:uka_multi>)
    set_tests_properties(ukadll_adapter PROPERTIES ENVIRONMENT "SAORI_FALLBACK_PATH=;SAORI_FALLBACK_ALWAYS=")

    uka_fixture(uka_direct STATELESS uka_named.dll)
    uka_fixture(uka_named NAMED uka_named.so)
    uka_fixture(uka_alternate NAMED uka_named.dll)
    uka_fixture(uka_retained RETAINED_REQUEST uka_retained.so)
    foreach(scenario fallback forced)
        add_test(NAME ukadll_${scenario} COMMAND host_tests --script
            "${CMAKE_CURRENT_SOURCE_DIR}/scripts/${scenario}.js" $<TARGET_FILE:quickshiori>
            $<TARGET_FILE:ukadll> $<TARGET_FILE:uka_direct> $<TARGET_FILE:uka_named> $<TARGET_FILE:uka_retained>)
        set_tests_properties(ukadll_${scenario} PROPERTIES ENVIRONMENT
            "SAORI_FALLBACK_PATH=${CMAKE_CURRENT_BINARY_DIR}/absent::$<TARGET_FILE_DIR:uka_alternate>;SAORI_FALLBACK_ALWAYS=$<STREQUAL:${scenario},forced>")
    endforeach()
endif()
