# Unit tests of the GMP import, edit and analysis status of us_gmp_autoflow.  No database.

include(GoogleTest)

file(GLOB GMP_AUTOFLOW_TEST_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/test_us_gmp_autoflow_*.cpp")

add_executable(test_us_gmp_autoflow
        test_gmp_autoflow_main.cpp
        ${GMP_AUTOFLOW_TEST_SOURCES}
        )
target_link_libraries(test_us_gmp_autoflow PRIVATE UltraScan3::Utils_Static gtest)
target_compile_definitions(test_us_gmp_autoflow PRIVATE GMP_AUTOFLOW_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
set_target_properties(test_us_gmp_autoflow PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
gtest_discover_tests(test_us_gmp_autoflow
        PROPERTIES
            LABELS gtest-unit-gmp-autoflow
            TIMEOUT 60
        DISCOVERY_TIMEOUT 60
        )
