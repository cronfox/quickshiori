cmake_minimum_required(VERSION 3.20)
string(RANDOM LENGTH 12 nonce)
set(root "${BUILD}/tests/relocation-${nonce}")
file(MAKE_DIRECTORY "${root}/cwd")
execute_process(COMMAND "${CMAKE_COMMAND}" --install "${BUILD}"
    --component QuickShiori --prefix "${root}/stage"
    RESULT_VARIABLE result)
if(result EQUAL 0)
    file(RENAME "${root}/stage" "${root}/package")
    get_filename_component(SAORI_NAME "${SAORI_FIXTURE}" NAME)
    file(COPY "${SAORI_FIXTURE}" DESTINATION "${root}/package")
    configure_file("${CMAKE_CURRENT_LIST_DIR}/installed.js" "${root}/package/installed.js" @ONLY)
    execute_process(COMMAND "${CMAKE_COMMAND}" -E env --unset=LD_LIBRARY_PATH
        --unset=SAORI_FALLBACK_PATH --unset=SAORI_FALLBACK_ALWAYS
        ${EMULATOR} "${HOST}" --installed "${root}/package/${LIBRARY}"
        WORKING_DIRECTORY "${root}/cwd" RESULT_VARIABLE result)
endif()
file(REMOVE_RECURSE "${root}")
if(NOT result EQUAL 0)
    message(FATAL_ERROR "Installed runtime test failed: ${result}")
endif()
