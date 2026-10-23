# Require the intended parser rejection, rather than an unrelated process lookup failure.
if(NOT DEFINED CLI OR NOT DEFINED EXPECTED)
    message(FATAL_ERROR "CLI and EXPECTED are required")
endif()
execute_process(COMMAND "${CLI}" ${CLI_ARGS}
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE diagnostic
    TIMEOUT 5)
if(NOT result MATCHES "^[0-9]+$" OR result EQUAL 0)
    message(FATAL_ERROR "Expected a normal nonzero CLI exit, got: ${result}")
endif()
string(STRIP "${diagnostic}" diagnostic)
if(NOT diagnostic STREQUAL EXPECTED)
    message(FATAL_ERROR "Expected diagnostic '${EXPECTED}', got '${diagnostic}' (stdout '${output}')")
endif()
