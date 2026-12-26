add_executable(fmo_fixture fmo_fixture.cpp)
target_compile_features(fmo_fixture PRIVATE cxx_std_20)
if(MSVC)
    target_compile_options(fmo_fixture PRIVATE /utf-8)
elseif(MINGW)
    target_link_options(fmo_fixture PRIVATE -municode)
endif()

set(stage "${CMAKE_CURRENT_BINARY_DIR}/installed")
add_test(NAME windows_install COMMAND "${CMAKE_COMMAND}" --install "${CMAKE_BINARY_DIR}"
    --component QuickShiori --prefix "${stage}")
set_tests_properties(windows_install PROPERTIES FIXTURES_SETUP windows_modules)

add_test(NAME windows_fmo COMMAND fmo_fixture "$<TARGET_FILE:host_tests>" --script
    "${CMAKE_CURRENT_SOURCE_DIR}/fmo/index.js" "${stage}/quickshiori.dll" "${stage}/ukafmo.dll")
# Never modify shared objects owned by a running baseware.
set_tests_properties(windows_fmo PROPERTIES SKIP_RETURN_CODE 77 RESOURCE_LOCK SakuraFMO
    FIXTURES_REQUIRED windows_modules TIMEOUT 30)
if(TARGET winrtmc_plugin)
    add_test(NAME windows_media COMMAND host_tests --script
        "${CMAKE_CURRENT_SOURCE_DIR}/media/index.js" "${stage}/quickshiori.dll" "${stage}/winrtmc.dll")
    set_tests_properties(windows_media PROPERTIES FIXTURES_REQUIRED windows_modules TIMEOUT 30)
endif()
