if(NOT DEFINED LOADER)
    message(FATAL_ERROR "LOADER is required")
endif()

if(NOT DEFINED OBJECT_FILE)
    message(FATAL_ERROR "OBJECT_FILE is required")
endif()

if(NOT DEFINED EXPECTED_STDOUT)
    message(FATAL_ERROR "EXPECTED_STDOUT is required")
endif()

execute_process(
    COMMAND "${LOADER}" load "${OBJECT_FILE}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE stdout
    ERROR_VARIABLE stderr
)

string(REPLACE "\r\n" "\n" stdout "${stdout}")
string(REPLACE "\r\n" "\n" stderr "${stderr}")
string(STRIP "${stdout}" stdout)
string(STRIP "${stderr}" stderr)

if(NOT result EQUAL 0)
    message(FATAL_ERROR
        "Loader exited with ${result}\n"
        "stdout:\n${stdout}\n"
        "stderr:\n${stderr}\n")
endif()

if(NOT stdout STREQUAL "${EXPECTED_STDOUT}")
    message(FATAL_ERROR
        "Unexpected stdout\n"
        "expected: ${EXPECTED_STDOUT}\n"
        "actual: ${stdout}\n"
        "stderr:\n${stderr}\n")
endif()
