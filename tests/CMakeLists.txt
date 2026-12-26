add_executable(host_tests host.cpp)
target_compile_features(host_tests PRIVATE cxx_std_20)
target_link_libraries(host_tests PRIVATE ${CMAKE_DL_LIBS})
# Keep the test runner separate from dist, particularly for Windows DLL lookup.
set_target_properties(host_tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
if(MSVC)
    target_compile_options(host_tests PRIVATE /utf-8 /EHsc)
elseif(MINGW)
    target_link_options(host_tests PRIVATE -municode)
endif()

foreach(scenario IN ITEMS abi lifecycle errors multi timers)
    add_test(NAME runtime_${scenario} COMMAND host_tests --${scenario}
        "${CMAKE_CURRENT_SOURCE_DIR}/runtime/index.js" $<TARGET_FILE:quickshiori>)
    set_tests_properties(runtime_${scenario} PROPERTIES TIMEOUT 20)
endforeach()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME runtime_saori COMMAND host_tests --saori
        "${CMAKE_CURRENT_SOURCE_DIR}/runtime/index.js" $<TARGET_FILE:quickshiori> $<TARGET_FILE:qjs>)
    set_tests_properties(runtime_saori PROPERTIES TIMEOUT 20)
endif()

add_test(NAME installed_runtime COMMAND "${CMAKE_COMMAND}"
    "-DBUILD=${CMAKE_BINARY_DIR}" "-DHOST=$<TARGET_FILE:host_tests>"
    "-DEMULATOR=${CMAKE_CROSSCOMPILING_EMULATOR}"
    "-DLIBRARY=$<TARGET_FILE_NAME:quickshiori>"
    "-DSAORI_FIXTURE=$<TARGET_FILE:uka_echo>"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/runtime/install.cmake")
set_tests_properties(installed_runtime PROPERTIES TIMEOUT 30)

add_subdirectory(ukadll)
add_subdirectory(resolve)
add_subdirectory(sqlite)
add_subdirectory(builtin)
if(TARGET winrtmc_plugin)
    add_test(NAME runtime_plugin COMMAND host_tests --plugin $<TARGET_FILE:winrtmc_plugin>)
    set_tests_properties(runtime_plugin PROPERTIES TIMEOUT 20)
endif()
if(TARGET ukafmo)
    add_subdirectory(windows)
endif()
