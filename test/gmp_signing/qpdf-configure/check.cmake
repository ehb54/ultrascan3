# cmake -DCASE=required|off -DSOURCE=... -DBINARY=... -DUS3_SOURCE_DIR=... -P check.cmake
# Configures the qpdf check with qpdf hidden and checks the outcome.
set(ENV{PKG_CONFIG_LIBDIR} /nonexistent)
set(ENV{PKG_CONFIG_PATH} "")
set(args -DCMAKE_DISABLE_FIND_PACKAGE_qpdf=ON -DUS3_SOURCE_DIR=${US3_SOURCE_DIR})
if(CASE STREQUAL "off")
    list(APPEND args -DUS3_GMP_BASE_PDF=OFF)
endif()
file(REMOVE_RECURSE "${BINARY}")
execute_process(COMMAND "${CMAKE_COMMAND}" -S "${SOURCE}" -B "${BINARY}" ${args}
                RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(CASE STREQUAL "off")
    if(NOT result EQUAL 0 OR NOT out MATCHES "base PDF reports turned off")
        message(FATAL_ERROR "configuring with US3_GMP_BASE_PDF=OFF and no qpdf should pass:\n${out}")
    endif()
elseif(result EQUAL 0 OR NOT out MATCHES "qpdf \\(libqpdf\\) is required")
    message(FATAL_ERROR "configuring without qpdf should fail:\n${out}")
endif()
